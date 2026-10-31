#include "ShareService.h"

#include "Names.h"
#include "Text.h"

#include <gio/gunixfdlist.h>
#include <glib-unix.h>
#include <ftw.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr unsigned GenerationDebounceMs = 300;
        constexpr unsigned GoodbyeFlushMs = 400;
        constexpr unsigned GoodbyePollMs = 20;
        constexpr size_t MaxQueuedFrames = 64;
        constexpr int MaxUnpairedPerAddress = 1;
        constexpr int MaxUnpairedPeers = 16;
        constexpr const char* LoginBus = "org.freedesktop.login1";
        constexpr const char* LoginPath = "/org/freedesktop/login1";
        constexpr const char* LoginManager = "org.freedesktop.login1.Manager";
        constexpr int FolderDepthForRemoval = 16;

        double Now()
        {
            return static_cast<double>(g_get_real_time()) / 1e6;
        }

        int RemoveEntry(const char* path, const struct stat*, int, struct FTW* info)
        {
            // The folder itself stays.
            if (info->level > 0)
            {
                remove(path);
            }
            return 0;
        }

        // The name this machine goes by: the device name from Settings (its
        // pretty host name), or the user's name and the host name.
        std::string DeviceName()
        {
            std::string pretty;
            if (g_autoptr(GKeyFile) info = g_key_file_new(); g_key_file_load_from_file(info, "/etc/machine-info", G_KEY_FILE_NONE, nullptr))
            {
                if (g_autofree char* value = g_key_file_get_string(info, G_KEY_FILE_DESKTOP_GROUP, "PRETTY_HOSTNAME", nullptr))
                {
                    pretty = value;
                }
            }
            if (pretty.empty())
            {
                // machine-info has no group header, so GKeyFile cannot read it: scan lines.
                g_autofree char* data = nullptr;
                if (g_file_get_contents("/etc/machine-info", &data, nullptr, nullptr))
                {
                    for (const std::string& line : Lines(data))
                    {
                        if (line.rfind("PRETTY_HOSTNAME=", 0) == 0)
                        {
                            pretty = line.substr(std::string("PRETTY_HOSTNAME=").size());
                            if (pretty.size() >= 2 && (pretty.front() == '"' || pretty.front() == '\'') && pretty.back() == pretty.front())
                            {
                                pretty = pretty.substr(1, pretty.size() - 2);
                            }
                        }
                    }
                }
            }
            if (!pretty.empty())
            {
                return SanitizeText(pretty, MaxPeerNameBytes);
            }
            const std::string host = g_get_host_name();
            const std::string user = g_get_real_name();
            if (!user.empty() && user != "Unknown")
            {
                return SanitizeText(user + " on " + host, MaxPeerNameBytes);
            }
            return SanitizeText(host, MaxPeerNameBytes);
        }
    }

    // One control connection: frames to send wait in a queue that a writer
    // thread drains, so the main thread never blocks on a slow peer.
    struct ShareService::Link
    {
        std::mutex mutex;
        std::condition_variable wake;
        std::deque<Fields> queue;
        bool outgoing{};
        bool done{};
        Channel* channel{};

        void Enqueue(Fields fields)
        {
            std::lock_guard lock(mutex);
            if (!done && queue.size() < MaxQueuedFrames)
            {
                queue.push_back(std::move(fields));
                wake.notify_one();
            }
        }

        bool Drained()
        {
            std::lock_guard lock(mutex);
            return queue.empty() || done;
        }

        void Stop()
        {
            std::lock_guard lock(mutex);
            done = true;
            wake.notify_all();
        }

        // Ends the link from outside: wakes the reader too.
        void Shut()
        {
            std::lock_guard lock(mutex);
            done = true;
            wake.notify_all();
            if (channel != nullptr)
            {
                channel->Close();
            }
        }

        void Write()
        {
            while (true)
            {
                Fields next;
                {
                    std::unique_lock lock(mutex);
                    wake.wait(lock, [&] { return done || !queue.empty(); });
                    if (queue.empty())
                    {
                        return;
                    }
                    next = std::move(queue.front());
                }
                if (!channel->WriteFrame(next))
                {
                    Stop();
                    return;
                }
                std::lock_guard lock(mutex);
                if (!queue.empty())
                {
                    queue.pop_front();
                }
            }
        }
    };

    ShareService::ShareService(ShareSettings settings, ShareCallbacks callbacks)
        : m_settings{std::move(settings)}
        , m_callbacks{std::move(callbacks)}
        , m_book{m_settings.peersFile}
    {
    }

    ShareService::~ShareService()
    {
        if (!m_running)
        {
            return;
        }
        SayGoodbye(false);
        m_stopping = true;
        m_alive.reset();
        for (const guint timer : {m_keepaliveTimer, m_dialTimer, m_statsTimer, m_generationTimer})
        {
            if (timer != 0)
            {
                g_source_remove(timer);
            }
        }
        if (m_networkSignal != 0)
        {
            g_signal_handler_disconnect(g_network_monitor_get_default(), m_networkSignal);
        }
        if (m_udpSource != nullptr)
        {
            g_source_destroy(m_udpSource);
            g_source_unref(m_udpSource);
        }
        g_clear_object(&m_udp);
        if (m_cancel != nullptr)
        {
            g_cancellable_cancel(m_cancel);
            g_object_unref(m_cancel);
        }
        if (m_system != nullptr)
        {
            if (m_sleepSubscription != 0)
            {
                g_dbus_connection_signal_unsubscribe(m_system, m_sleepSubscription);
            }
            g_object_unref(m_system);
        }
        if (m_sleepLock >= 0)
        {
            close(m_sleepLock);
        }
        if (m_shareMonitor != nullptr)
        {
            g_file_monitor_cancel(m_shareMonitor);
            g_object_unref(m_shareMonitor);
        }
        SaveBook();
        m_listener.Stop();
        {
            std::lock_guard lock(m_channelMutex);
            for (Channel* channel : m_channels)
            {
                channel->Close();
            }
        }
        std::unique_lock lock(m_workMutex);
        m_workDone.wait_for(lock, std::chrono::seconds(3), [&] { return m_workers == 0; });
    }

    void ShareService::Post(std::function<void()> work)
    {
        struct Job
        {
            std::weak_ptr<int> alive;
            std::function<void()> work;
        };
        auto* job = new Job{m_alive, std::move(work)};
        g_main_context_invoke_full(
            nullptr, G_PRIORITY_DEFAULT,
            [](gpointer data) -> gboolean {
                auto* job = static_cast<Job*>(data);
                if (job->alive.lock())
                {
                    job->work();
                }
                delete job;
                return G_SOURCE_REMOVE;
            },
            job, nullptr);
    }

    void ShareService::TrackChannel(Channel* channel, bool add)
    {
        std::lock_guard lock(m_channelMutex);
        if (add)
        {
            m_channels.insert(channel);
        }
        else
        {
            m_channels.erase(channel);
        }
    }

    bool ShareService::Start()
    {
        if (!g_tls_backend_supports_tls(g_tls_backend_get_default()))
        {
            std::cerr << "sharing is off: no TLS support (install glib-networking)" << std::endl;
            return false;
        }
        if (!m_fs.Open(m_settings.shareFolder))
        {
            std::cerr << "sharing is off: " << m_settings.shareFolder << " is not a folder" << std::endl;
            return false;
        }
        if (!m_identity.LoadOrCreate(m_settings.dataFolder + "/identity"))
        {
            std::cerr << "sharing is off: cannot make this machine's identity" << std::endl;
            return false;
        }
        m_fs.SweepPartials();
        g_mkdir_with_parents(m_settings.cacheFolder.c_str(), 0700);
        nftw(m_settings.cacheFolder.c_str(), RemoveEntry, FolderDepthForRemoval, FTW_DEPTH | FTW_PHYS);

        m_book.Load();
        m_selfName = DeviceName();
        m_table.SetSelf(m_identity.Fingerprint());
        m_table.SetLimits(m_settings.testMode ? MaxUnpairedPeers : MaxUnpairedPerAddress, MaxUnpairedPeers);
        const double now = Now();
        for (const KnownPeer& peer : m_book.Paired())
        {
            m_table.Remember(peer, now);
        }

        m_port = m_listener.Start(m_identity, [this](Channel& channel, const std::string& address) {
            {
                std::lock_guard lock(m_workMutex);
                ++m_workers;
            }
            HandleConnection(channel, address);
            std::lock_guard lock(m_workMutex);
            --m_workers;
            m_workDone.notify_all();
        });
        if (m_port == 0)
        {
            std::cerr << "sharing is off: cannot listen" << std::endl;
            return false;
        }
        m_running = true;
        m_ifaces = LocalInterfaces(m_settings.testMode);
        OpenBeacons();
        AnnounceBurst();
        ScheduleKeepalive();
        m_dialTimer = g_timeout_add(DialTickMs, [](gpointer data) -> gboolean {
            static_cast<ShareService*>(data)->DialTick();
            return G_SOURCE_CONTINUE;
        }, this);
        m_networkSignal = g_signal_connect_swapped(g_network_monitor_get_default(), "network-changed", G_CALLBACK(+[](ShareService* self, gboolean) {
            self->m_ifaces = LocalInterfaces(self->m_settings.testMode);
            self->AnnounceBurst();
        }), this);
        WatchSleep();
        WatchShareFolder();
        std::cout << "sharing " << m_settings.shareFolder << " as \"" << m_selfName << "\" on port " << m_port << std::endl;
        Publish();
        return true;
    }

    std::vector<PeerView> ShareService::Peers() const
    {
        std::vector<PeerView> views;
        if (!m_running)
        {
            return views;
        }
        PeerView self;
        self.fingerprint = m_identity.Fingerprint();
        self.name = m_selfName;
        self.state = PeerState::Online;
        self.self = true;
        self.paired = true;
        views.push_back(std::move(self));
        for (PeerView& view : m_table.Views())
        {
            const auto progress = m_progress.find(view.fingerprint);
            if (progress != m_progress.end())
            {
                view.progress = progress->second.fraction;
                view.progressNote = progress->second.current;
                view.filesDone = progress->second.filesDone;
                view.filesTotal = progress->second.filesTotal;
                view.queued = progress->second.queued;
                view.waiting = progress->second.waiting;
            }
            views.push_back(std::move(view));
        }
        return views;
    }

    bool ShareService::IsPaired(const std::string& fingerprint) const
    {
        return m_table.Paired(fingerprint);
    }

    void ShareService::Publish()
    {
        if (m_callbacks.peersChanged)
        {
            m_callbacks.peersChanged(Peers());
        }
    }

    // ---- Beacons ----

    void ShareService::OpenBeacons()
    {
        g_autoptr(GError) error = nullptr;
        m_udp = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_DEFAULT, &error);
        if (m_udp == nullptr)
        {
            std::cerr << "no discovery: " << error->message << std::endl;
            return;
        }
        g_socket_set_broadcast(m_udp, TRUE);
        g_socket_set_blocking(m_udp, FALSE);
        g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
        g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, BeaconPort);
        if (!g_socket_bind(m_udp, address, TRUE, &error))
        {
            std::cerr << "no discovery: " << error->message << std::endl;
            g_clear_object(&m_udp);
            return;
        }
        m_udpSource = g_socket_create_source(m_udp, G_IO_IN, nullptr);
        g_source_set_callback(m_udpSource, G_SOURCE_FUNC(+[](GSocket*, GIOCondition, gpointer data) -> gboolean {
            static_cast<ShareService*>(data)->OnDatagram();
            return G_SOURCE_CONTINUE;
        }), this, nullptr);
        g_source_attach(m_udpSource, nullptr);
    }

    void ShareService::SendBeacon(const Beacon& beacon, uint32_t address)
    {
        if (m_udp == nullptr)
        {
            return;
        }
        g_autoptr(GSocketAddress) to = g_inet_socket_address_new_from_string(FormatIpv4(address).c_str(), BeaconPort);
        const std::string data = EncodeBeacon(beacon);
        g_socket_send_to(m_udp, to, data.data(), data.size(), nullptr, nullptr);
    }

    void ShareService::BroadcastBeacon(bool query, bool goodbye, bool asleep)
    {
        Beacon beacon;
        beacon.fingerprint = m_identity.Fingerprint();
        beacon.port = m_port;
        beacon.name = m_selfName;
        beacon.query = query;
        beacon.goodbye = goodbye;
        beacon.asleep = asleep;
        for (const Iface& iface : m_ifaces)
        {
            SendBeacon(beacon, iface.broadcast);
        }
    }

    void ShareService::AnnounceBurst()
    {
        struct Burst
        {
            ShareService* self;
            std::weak_ptr<int> alive;
            unsigned generation;
        };
        m_goodbyeSent = false;
        // A newer burst replaces the one in progress.
        const unsigned generation = ++m_burstGeneration;
        for (const unsigned delay : AnnounceBurstMs)
        {
            g_timeout_add(delay, [](gpointer data) -> gboolean {
                std::unique_ptr<Burst> burst(static_cast<Burst*>(data));
                if (burst->alive.lock() && burst->generation == burst->self->m_burstGeneration)
                {
                    burst->self->BroadcastBeacon(true, false, false);
                }
                return G_SOURCE_REMOVE;
            }, new Burst{this, m_alive, generation});
        }
    }

    void ShareService::ScheduleKeepalive()
    {
        const double base = PresenceTiming{}.keepalive * 1000;
        const double jitter = (g_random_double() * 2 - 1) * KeepaliveJitter;
        m_keepaliveTimer = g_timeout_add(static_cast<guint>(base * (1 + jitter)), [](gpointer data) -> gboolean {
            auto* self = static_cast<ShareService*>(data);
            self->m_ifaces = LocalInterfaces(self->m_settings.testMode);
            self->BroadcastBeacon(false, false, false);
            self->m_keepaliveTimer = 0;
            self->ScheduleKeepalive();
            return G_SOURCE_REMOVE;
        }, this);
    }

    void ShareService::OnDatagram()
    {
        char buffer[MaxBeaconBytes + 1];
        while (m_udp != nullptr)
        {
            g_autoptr(GSocketAddress) from = nullptr;
            g_autoptr(GError) error = nullptr;
            const gssize size = g_socket_receive_from(m_udp, &from, buffer, sizeof(buffer), nullptr, &error);
            if (size < 0)
            {
                return;
            }
            if (from == nullptr || !G_IS_INET_SOCKET_ADDRESS(from))
            {
                continue;
            }
            g_autofree char* text = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(from)));
            const uint32_t address = ParseIpv4(text);
            if (const auto beacon = ParseBeacon(std::string_view(buffer, static_cast<size_t>(size))))
            {
                HandleBeacon(*beacon, address);
            }
        }
    }

    void ShareService::HandleBeacon(const Beacon& beacon, uint32_t address)
    {
        if (beacon.fingerprint == m_identity.Fingerprint() || !OnLink(address, m_ifaces))
        {
            return;
        }
        {
            std::lock_guard lock(m_bookMutex);
            if (m_book.IsBlocked(beacon.fingerprint))
            {
                return;
            }
        }
        const bool known = m_table.Knows(beacon.fingerprint);
        const bool changed = m_table.OnBeacon(beacon, address, Now());
        if (beacon.query && !known && !beacon.goodbye)
        {
            // Answer once, after a random moment, so a crowd does not all answer together.
            const double now = Now();
            double& last = m_lastReply[beacon.fingerprint];
            if (now - last >= QueryReplyMinGapSeconds)
            {
                last = now;
                struct Reply
                {
                    ShareService* self;
                    std::weak_ptr<int> alive;
                    uint32_t address;
                };
                auto* reply = new Reply{this, m_alive, address};
                g_timeout_add(g_random_int_range(0, static_cast<gint>(QueryReplyJitterMs)), [](gpointer data) -> gboolean {
                    std::unique_ptr<Reply> reply(static_cast<Reply*>(data));
                    if (reply->alive.lock())
                    {
                        ShareService* self = reply->self;
                        if (self->m_settings.testMode)
                        {
                            // Instances on one machine share an address: say it to all of them.
                            self->BroadcastBeacon(false, false, false);
                        }
                        else
                        {
                            Beacon mine;
                            mine.fingerprint = self->m_identity.Fingerprint();
                            mine.port = self->m_port;
                            mine.name = self->m_selfName;
                            self->SendBeacon(mine, reply->address);
                        }
                    }
                    return G_SOURCE_REMOVE;
                }, reply);
            }
        }
        if (changed)
        {
            Publish();
        }
        for (const std::string& fingerprint : m_table.DialCandidates(Now()))
        {
            Dial(fingerprint);
        }
    }

    // ---- Connections to paired machines ----

    void ShareService::DialTick()
    {
        if (m_table.Tick(Now()))
        {
            Publish();
        }
        for (const std::string& fingerprint : m_table.DialCandidates(Now()))
        {
            Dial(fingerprint);
        }
    }

    void ShareService::Dial(const std::string& fingerprint)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_table.Where(fingerprint, address, port))
        {
            return;
        }
        m_table.OnDialStarted(fingerprint);
        {
            std::lock_guard lock(m_workMutex);
            ++m_workers;
        }
        std::thread([this, fingerprint, address, port] {
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            bool ready = false;
            if (channel)
            {
                TrackChannel(channel.get(), true);
                Fields reply;
                ready = channel->WriteFrame({"CONTROL"}) && channel->ReadFrame(reply) && !reply.empty() && reply[0] == "OK";
            }
            if (ready)
            {
                RunControl(*channel, true);
            }
            else
            {
                Post([this, fingerprint] {
                    if (m_table.OnDialFailed(fingerprint, Now()))
                    {
                        Publish();
                    }
                });
            }
            if (channel)
            {
                TrackChannel(channel.get(), false);
            }
            channel.reset();
            std::lock_guard lock(m_workMutex);
            --m_workers;
            m_workDone.notify_all();
        }).detach();
    }

    void ShareService::RunControl(Channel& channel, bool outgoing)
    {
        const std::string fingerprint = channel.PeerFingerprint();
        auto link = std::make_shared<Link>();
        link->outgoing = outgoing;
        link->channel = &channel;
        channel.SetIdleForever();
        // The lower fingerprint is the one that should have dialed.
        const bool preferred = outgoing == (m_identity.Fingerprint() < fingerprint);
        {
            std::lock_guard lock(m_linkMutex);
            const auto existing = m_links.find(fingerprint);
            if (existing != m_links.end())
            {
                const bool existingPreferred = existing->second->outgoing == (m_identity.Fingerprint() < fingerprint);
                if (existingPreferred && !preferred && !existing->second->done)
                {
                    return;
                }
                existing->second->Shut();
            }
            m_links[fingerprint] = link;
        }
        std::thread writer([link] { link->Write(); });
        Post([this, fingerprint] {
            if (m_table.OnLinkUp(fingerprint, Now()))
            {
                Publish();
            }
        });
        if (m_watching)
        {
            link->Enqueue({"SUBSCRIBE"});
        }
        link->Enqueue({"GENERATION", std::to_string(m_generation.load())});

        Fields frame;
        while (!m_stopping && channel.ReadFrame(frame))
        {
            if (frame.empty())
            {
                continue;
            }
            const std::string& verb = frame[0];
            if (verb == "SUBSCRIBE")
            {
                {
                    std::lock_guard lock(m_linkMutex);
                    m_subscribers.insert(fingerprint);
                }
                {
                    std::lock_guard lock(m_statsMutex);
                    if (m_sharedStats.known)
                    {
                        link->Enqueue(EncodeStats(m_sharedStats));
                    }
                }
                Post([this] { CheckWatched(); });
            }
            else if (verb == "UNSUBSCRIBE")
            {
                {
                    std::lock_guard lock(m_linkMutex);
                    m_subscribers.erase(fingerprint);
                }
                Post([this] { CheckWatched(); });
            }
            else if (verb == "STATS")
            {
                if (auto stats = ParseStats(frame))
                {
                    Post([this, fingerprint, stats = std::move(*stats)] {
                        if (m_table.OnStats(fingerprint, stats, Now()))
                        {
                            Publish();
                        }
                    });
                }
            }
            else if (verb == "GENERATION")
            {
                Post([this, fingerprint] {
                    if (m_callbacks.shareChanged)
                    {
                        m_callbacks.shareChanged(fingerprint);
                    }
                });
            }
            else if (verb == "GOODBYE")
            {
                const bool asleep = frame.size() > 1 && frame[1] == "asleep";
                CancelSending(fingerprint);
                Post([this, fingerprint, asleep] {
                    if (m_table.OnGoodbye(fingerprint, asleep, Now()))
                    {
                        Publish();
                    }
                });
            }
        }

        bool replaced = false;
        {
            std::lock_guard lock(m_linkMutex);
            const auto current = m_links.find(fingerprint);
            if (current != m_links.end() && current->second == link)
            {
                m_links.erase(current);
                m_subscribers.erase(fingerprint);
            }
            else
            {
                replaced = true;
            }
        }
        link->Stop();
        writer.join();
        {
            std::lock_guard lock(link->mutex);
            link->channel = nullptr;
        }
        if (!replaced)
        {
            Post([this, fingerprint] {
                if (m_table.OnLinkDown(fingerprint, Now()))
                {
                    Publish();
                }
                CheckWatched();
            });
        }
    }

    void ShareService::SendAll(const Fields& fields)
    {
        std::lock_guard lock(m_linkMutex);
        for (const auto& [fingerprint, link] : m_links)
        {
            link->Enqueue(fields);
        }
    }

    void ShareService::SayGoodbye(bool asleep)
    {
        if (!m_running || m_goodbyeSent)
        {
            return;
        }
        m_goodbyeSent = true;
        SendAll({"GOODBYE", asleep ? "asleep" : "off"});
        BroadcastBeacon(false, true, asleep);
        // Give the writers a moment to put it on the wire.
        std::vector<std::shared_ptr<Link>> links;
        {
            std::lock_guard lock(m_linkMutex);
            for (const auto& [fingerprint, link] : m_links)
            {
                links.push_back(link);
            }
        }
        for (unsigned waited = 0; waited < GoodbyeFlushMs; waited += GoodbyePollMs)
        {
            if (std::all_of(links.begin(), links.end(), [](const auto& link) { return link->Drained(); }))
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(GoodbyePollMs));
        }
    }

    // ---- Stats ----

    void ShareService::SetWatching(bool watching)
    {
        if (m_watching.exchange(watching) == watching || !m_running)
        {
            return;
        }
        SendAll({watching ? "SUBSCRIBE" : "UNSUBSCRIBE"});
    }

    bool ShareService::BeingWatched() const
    {
        return m_lastWatched;
    }

    void ShareService::CheckWatched()
    {
        bool any = false;
        {
            std::lock_guard lock(m_linkMutex);
            any = !m_subscribers.empty();
        }
        if (any != m_lastWatched)
        {
            m_lastWatched = any;
            if (m_callbacks.watchedChanged)
            {
                m_callbacks.watchedChanged(any);
            }
            if (any)
            {
                PushStats();
            }
        }
    }

    void ShareService::SetLocalStats(const PeerStats& stats)
    {
        if (!m_running || (m_localStats == stats && m_localStats.known))
        {
            return;
        }
        m_localStats = stats;
        m_localStats.known = true;
        {
            std::lock_guard lock(m_statsMutex);
            m_sharedStats = m_localStats;
        }
        PushStats();
    }

    void ShareService::PushStats()
    {
        if (!m_lastWatched || !m_localStats.known)
        {
            return;
        }
        const double wait = m_lastStatsPush + MinStatsIntervalSeconds - Now();
        if (wait > 0)
        {
            if (m_statsTimer == 0)
            {
                m_statsTimer = g_timeout_add(static_cast<guint>(wait * 1000) + 1, [](gpointer data) -> gboolean {
                    auto* self = static_cast<ShareService*>(data);
                    self->m_statsTimer = 0;
                    self->PushStats();
                    return G_SOURCE_REMOVE;
                }, this);
            }
            return;
        }
        m_lastStatsPush = Now();
        const Fields fields = EncodeStats(m_localStats);
        std::lock_guard lock(m_linkMutex);
        for (const std::string& fingerprint : m_subscribers)
        {
            const auto link = m_links.find(fingerprint);
            if (link != m_links.end())
            {
                link->second->Enqueue(fields);
            }
        }
    }

    // ---- Sleep, and the shared folder changing ----

    void ShareService::WatchSleep()
    {
        g_autoptr(GError) error = nullptr;
        m_system = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
        if (m_system == nullptr)
        {
            return;
        }
        m_cancel = g_cancellable_new();
        m_sleepSubscription = g_dbus_connection_signal_subscribe(
            m_system, LoginBus, LoginManager, "PrepareForSleep", LoginPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
            [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant* parameters, gpointer data) {
                gboolean starting = FALSE;
                g_variant_get(parameters, "(b)", &starting);
                static_cast<ShareService*>(data)->OnSleep(starting);
            },
            this, nullptr);
        TakeSleepLock();
    }

    void ShareService::TakeSleepLock()
    {
        if (m_system == nullptr || m_sleepLock >= 0)
        {
            return;
        }
        g_dbus_connection_call_with_unix_fd_list(
            m_system, LoginBus, LoginPath, LoginManager, "Inhibit",
            g_variant_new("(ssss)", "sleep", "Gibson", "Tell the other computers this one is going to sleep", "delay"), G_VARIANT_TYPE("(h)"),
            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, m_cancel,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_autoptr(GUnixFDList) list = nullptr;
                g_autoptr(GVariant) reply = g_dbus_connection_call_with_unix_fd_list_finish(G_DBUS_CONNECTION(source), &list, result, &error);
                if (reply == nullptr || (error != nullptr && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)))
                {
                    return;
                }
                gint index = 0;
                g_variant_get(reply, "(h)", &index);
                auto* self = static_cast<ShareService*>(data);
                const int fd = g_unix_fd_list_get(list, index, nullptr);
                if (self->m_sleepLock >= 0)
                {
                    close(fd);
                }
                else
                {
                    self->m_sleepLock = fd;
                }
            },
            this);
    }

    void ShareService::OnSleep(bool starting)
    {
        if (starting)
        {
            SayGoodbye(true);
            if (m_sleepLock >= 0)
            {
                // Letting go lets the machine sleep.
                close(m_sleepLock);
                m_sleepLock = -1;
            }
            return;
        }
        TakeSleepLock();
        m_ifaces = LocalInterfaces(m_settings.testMode);
        AnnounceBurst();
    }

    void ShareService::WatchShareFolder()
    {
        g_autoptr(GFile) folder = g_file_new_for_path(m_settings.shareFolder.c_str());
        m_shareMonitor = g_file_monitor_directory(folder, G_FILE_MONITOR_NONE, nullptr, nullptr);
        if (m_shareMonitor != nullptr)
        {
            g_signal_connect_swapped(m_shareMonitor, "changed", G_CALLBACK(+[](ShareService* self, GFile*, GFile*, GFileMonitorEvent) {
                if (self->m_generationTimer == 0)
                {
                    self->m_generationTimer = g_timeout_add(GenerationDebounceMs, [](gpointer data) -> gboolean {
                        auto* service = static_cast<ShareService*>(data);
                        service->m_generationTimer = 0;
                        service->BumpGeneration();
                        return G_SOURCE_REMOVE;
                    }, self);
                }
            }), this);
        }
    }

    void ShareService::BumpGenerationFromWorker()
    {
        Post([this] { BumpGeneration(); });
    }

    void ShareService::BumpGeneration()
    {
        const uint32_t generation = ++m_generation;
        SendAll({"GENERATION", std::to_string(generation)});
    }

    // ---- The book ----

    bool ShareService::Paired(const std::string& fingerprint) const
    {
        std::lock_guard lock(m_bookMutex);
        return m_book.IsPaired(fingerprint);
    }

    std::string ShareService::PairedName(const std::string& fingerprint) const
    {
        std::lock_guard lock(m_bookMutex);
        for (const KnownPeer& peer : m_book.Paired())
        {
            if (peer.fingerprint == fingerprint)
            {
                return peer.name;
            }
        }
        return {};
    }

    void ShareService::AddPaired(const std::string& fingerprint, const std::string& name, const std::string& address)
    {
        std::lock_guard lock(m_bookMutex);
        m_book.Pair({fingerprint, SanitizeText(name, MaxPeerNameBytes), address, Now()});
        m_book.Save();
    }

    void ShareService::SaveBook()
    {
        std::lock_guard lock(m_bookMutex);
        m_book.Update(m_table.Known());
        m_book.Save();
    }

    void ShareService::Forget(const std::string& fingerprint)
    {
        CancelSending(fingerprint);
        {
            std::lock_guard lock(m_bookMutex);
            m_book.Forget(fingerprint);
            m_book.Save();
        }
        // Closing its connection makes it a stranger at once.
        {
            std::lock_guard lock(m_linkMutex);
            const auto link = m_links.find(fingerprint);
            if (link != m_links.end())
            {
                link->second->Shut();
                m_links.erase(link);
            }
            m_subscribers.erase(fingerprint);
        }
        m_table.Forget(fingerprint);
        CheckWatched();
        Publish();
    }

    void ShareService::Block(const std::string& fingerprint)
    {
        {
            std::lock_guard lock(m_bookMutex);
            m_book.Block(fingerprint);
            m_book.Save();
        }
        Forget(fingerprint);
    }

    void ShareService::ForgetAddressesForTests()
    {
        m_lastReply.clear();
    }
}
