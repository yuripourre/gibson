#include "DeskClient.h"

#include "LocalApi.h"
#include "Names.h"

#include <algorithm>
#include <iostream>

namespace Gibson::Desk
{
    namespace
    {
        constexpr unsigned FirstRetryMs = 250;
        constexpr unsigned MostRetryMs = 4000;
        // Opening a terminal there may take a login over ssh first.
        constexpr int64_t ExecAnswerUs = 60 * G_USEC_PER_SEC;
        constexpr const char* NotRunning = "Gibson's service is not running here; it is being started again.";
        constexpr const char* WentAway = "Gibson's service went away before it answered; it is being started again.";

        std::string BytesOf(const std::vector<uint8_t>& bytes)
        {
            return std::string(bytes.begin(), bytes.end());
        }
    }

    Client::Client(std::string path, ShareCallbacks callbacks)
        : m_path{std::move(path)}
        , m_callbacks{std::move(callbacks)}
    {
    }

    Client::~Client()
    {
        if (m_retry != 0)
        {
            g_source_remove(m_retry);
        }
        m_alive.reset();
        m_pool.Close();
        m_tracker.CloseAll();
        m_link.reset();
        m_pool.Wait(5);
    }

    void Client::Start()
    {
        Connect();
    }

    void Client::Connect()
    {
        if (m_link)
        {
            return;
        }
        const int fd = ConnectLocal(m_path);
        if (fd < 0)
        {
            Retry();
            return;
        }
        m_link = std::make_unique<Link>(
            LocalChannel(fd), [this](Message message) { OnMessage(std::move(message)); }, [this] { OnClosed(); });
        // Its display too: a service started before anyone logged in has none to show pictures on.
        const char* wayland = g_getenv("WAYLAND_DISPLAY");
        const char* x11 = g_getenv("DISPLAY");
        m_link->Send(Message{"HELLO", 0, "hello", PackArgs(Protocol, std::string(wayland ? wayland : ""), std::string(x11 ? x11 : "")), {}});
    }

    void Client::Retry()
    {
        if (m_retry != 0)
        {
            return;
        }
        m_retryMs = m_retryMs == 0 ? FirstRetryMs : std::min(MostRetryMs, m_retryMs * 2);
        m_retry = g_timeout_add(m_retryMs, &Client::OnRetry, this);
    }

    gboolean Client::OnRetry(gpointer data)
    {
        auto* self = static_cast<Client*>(data);
        self->m_retry = 0;
        self->Connect();
        return G_SOURCE_REMOVE;
    }

    void Client::OnClosed()
    {
        const bool was = m_ready;
        m_ready = false;
        m_link.reset();
        std::map<uint64_t, Pending> pending;
        pending.swap(m_pending);
        for (auto& [id, waiting] : pending)
        {
            if (waiting.lost)
            {
                waiting.lost(WentAway);
            }
        }
        if (was)
        {
            std::cerr << "desk: the Gibson service went away; connecting again" << std::endl;
        }
        Retry();
    }

    void Client::OnMessage(Message message)
    {
        if (message.kind == "HELLO")
        {
            int protocol = 0;
            bool remote = false;
            bool watched = false;
            std::string fingerprint;
            std::string folder;
            if (!ReadArgs(message.args, protocol, fingerprint, folder, remote, watched) || protocol != Protocol)
            {
                std::cerr << "desk: the Gibson service speaks another protocol (" << protocol << ", this desktop " << Protocol
                          << "); it must be updated with this one" << std::endl;
                m_link->Close();
                return;
            }
            m_fingerprint = fingerprint;
            m_shareFolder = folder;
            m_remoteCommands = remote;
            m_ready = true;
            m_retryMs = 0;
            Replay();
            if (watched != m_beingWatched)
            {
                m_beingWatched = watched;
                if (m_callbacks.watchedChanged)
                {
                    m_callbacks.watchedChanged(watched);
                }
            }
            return;
        }
        if (message.kind == "EV")
        {
            OnEvent(message);
            return;
        }
        if (message.kind == "PROG" || message.kind == "RES")
        {
            const auto found = m_pending.find(message.id);
            if (found == m_pending.end())
            {
                return;
            }
            std::function<void(const Message&)> answer = found->second.answer;
            if (message.kind == "RES")
            {
                m_pending.erase(found);
            }
            answer(message);
        }
    }

    void Client::OnEvent(const Message& message)
    {
        const std::string& verb = message.verb;
        const Fields& args = message.args;
        const ShareCallbacks& on = m_callbacks;
        std::string a;
        std::string b;
        std::string c;
        std::string d;
        if (size_t count = 0; verb == "peers" && ReadArgs(args, count))
        {
            m_incoming.clear();
            m_expected = count;
            if (count > 0)
            {
                return;
            }
        }
        else if (verb == "peer")
        {
            if (std::optional<PeerView> peer = Unpack<PeerView>(args))
            {
                m_incoming.push_back(std::move(*peer));
            }
            else
            {
                --m_expected;
            }
            if (m_incoming.size() < m_expected)
            {
                return;
            }
        }
        else
        {
            if (int count = 0; verb == "received" && ReadArgs(args, a, count, b) && on.received)
            {
                on.received(a, count, b);
            }
            else if (bool watched = false; verb == "watched" && ReadArgs(args, watched))
            {
                m_beingWatched = watched;
                if (on.watchedChanged)
                {
                    on.watchedChanged(watched);
                }
            }
            else if (verb == "share" && ReadArgs(args, a) && on.shareChanged)
            {
                on.shareChanged(a);
            }
            else if (verb == "remoterun" && ReadArgs(args, a, b) && on.remoteRun)
            {
                on.remoteRun(a, b);
            }
            else if (verb == "showing" && ReadArgs(args, a, b) && on.showing)
            {
                on.showing(a, b);
            }
            else if (bool needs = false; verb == "update" && ReadArgs(args, a, b, needs) && on.updateReceived)
            {
                on.updateReceived(a, b, needs);
            }
            else if (verb == "generating" && ReadArgs(args, a, b, c) && on.generating)
            {
                on.generating(a, b, c);
            }
            else if (float progress = 0; verb == "genprogress" && ReadArgs(args, a, b, c, progress, d) && on.genProgress)
            {
                on.genProgress(a, b, c, progress, d);
            }
            else if (verb == "genended" && ReadArgs(args, a, b, c, d) && on.genEnded)
            {
                on.genEnded(a, b, c, d);
            }
            else if (verb == "prismset" && ReadArgs(args, a, b) && on.prismSet)
            {
                on.prismSet(a, b, std::vector<uint8_t>(message.body.begin(), message.body.end()));
            }
            else if (bool remote = false, watched = false; verb == "state" && ReadArgs(args, remote, watched))
            {
                m_remoteCommands = remote;
                m_beingWatched = watched;
            }
            return;
        }
        m_peers = std::move(m_incoming);
        m_incoming = {};
        m_expected = 0;
        if (on.peersChanged)
        {
            on.peersChanged(m_peers);
        }
    }

    void Client::Replay()
    {
        Tell("watching", PackArgs(m_watching));
        if (m_webPort != 0)
        {
            Tell("webport", PackArgs(m_webPort));
        }
        if (m_remoteSet)
        {
            Tell("remotecommands", PackArgs(*m_remoteSet));
        }
        if (m_commands)
        {
            SetSharedCommands(*m_commands);
        }
        if (!m_prismKey.empty())
        {
            SendPrism();
        }
        for (const auto& [key, label] : m_updates)
        {
            Tell("update", PackArgs(label, key));
        }
    }

    void Client::Tell(const std::string& verb, Fields args, std::string body)
    {
        if (m_link && m_ready)
        {
            m_link->Send(Message{"REQ", 0, verb, std::move(args), std::move(body)});
        }
    }

    void Client::Ask(const std::string& verb, Fields args, std::string body, Pending pending)
    {
        if (!m_link || !m_ready)
        {
            // Not from inside the caller: answers come later, as they do over the link.
            g_idle_add_once(
                [](gpointer data) {
                    std::unique_ptr<Pending> waiting(static_cast<Pending*>(data));
                    if (waiting->lost)
                    {
                        waiting->lost(NotRunning);
                    }
                },
                new Pending(std::move(pending)));
            return;
        }
        const uint64_t id = m_nextId++;
        m_pending[id] = std::move(pending);
        m_link->Send(Message{"REQ", id, verb, std::move(args), std::move(body)});
    }

    void Client::AskDone(const std::string& verb, Fields args, std::string body, std::function<void(bool ok, const std::string& error)> done)
    {
        Ask(verb, std::move(args), std::move(body),
            Pending{[done](const Message& reply) {
                        bool ok = false;
                        std::string error;
                        if (!ReadArgs(reply.args, ok, error))
                        {
                            ok = false;
                            error = "The Gibson service answered in a way this desktop does not read.";
                        }
                        done(ok, error);
                    },
                [done](const std::string& why) { done(false, why); }});
    }

    bool Client::IsPaired(const std::string& fingerprint) const
    {
        return std::any_of(m_peers.begin(), m_peers.end(), [&](const PeerView& peer) { return peer.fingerprint == fingerprint && peer.paired; });
    }

    void Client::ProbeHostsNow()
    {
        Tell("probe", {});
    }

    void Client::SetWatching(bool watching)
    {
        m_watching = watching;
        Tell("watching", PackArgs(watching));
    }

    void Client::SetLocalWebPort(uint16_t port)
    {
        m_webPort = port;
        Tell("webport", PackArgs(port));
    }

    void Client::SendPrism()
    {
        const std::vector<uint8_t> mesh = !m_prismKey.empty() && m_reader ? m_reader(m_prismKey) : std::vector<uint8_t>();
        Tell("prism", PackArgs(m_prismKey), BytesOf(mesh));
    }

    void Client::SetLocalPrismModel(const std::string& key)
    {
        m_prismKey = key;
        SendPrism();
    }

    void Client::SetLocalUpdate(const std::string& label, const std::string& key)
    {
        if (label.empty())
        {
            m_updates.erase(key);
        }
        else
        {
            m_updates[key] = label;
        }
        Tell("update", PackArgs(label, key));
    }

    void Client::SetRemoteCommands(bool on)
    {
        m_remoteSet = on;
        m_remoteCommands = on;
        Tell("remotecommands", PackArgs(on));
    }

    void Client::SetSharedCommands(std::vector<PeerCommand> commands)
    {
        m_commands = commands;
        FieldWriter writer;
        VisitAll(writer, commands, MaxSharedCommands * 4);
        Tell("sharedcommands", std::move(writer.out));
    }

    void Client::Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress)
    {
        Ask("pair", PackArgs(fingerprint), {},
            Pending{[progress](const Message& reply) {
                        std::optional<PairProgress> told = Unpack<PairProgress>(reply.args);
                        if (told)
                        {
                            progress(*told);
                        }
                        else if (reply.kind == "RES")
                        {
                            progress(PairProgress{true, false, "The Gibson service answered in a way this desktop does not read."});
                        }
                    },
                [progress](const std::string& why) { progress(PairProgress{true, false, why}); }});
    }

    void Client::Forget(const std::string& fingerprint)
    {
        Tell("forget", PackArgs(fingerprint));
    }

    void Client::Block(const std::string& fingerprint)
    {
        Tell("block", PackArgs(fingerprint));
    }

    void Client::SetIslandPlace(const std::string& fingerprint, float x, float z)
    {
        Tell("island", PackArgs(fingerprint, x, z));
    }

    void Client::SetIslandLocked(const std::string& fingerprint, bool locked)
    {
        Tell("islandlock", PackArgs(fingerprint, locked));
    }

    void Client::List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done)
    {
        Ask("list", PackArgs(fingerprint, relative), {},
            Pending{[done](const Message& reply) {
                        std::optional<RemoteListing> listing = Unpack<RemoteListing>(reply.args);
                        done(listing ? std::move(*listing) : RemoteListing{false, "The Gibson service answered in a way this desktop does not read.", {}});
                    },
                [done](const std::string& why) { done(RemoteListing{false, why, {}}); }});
    }

    void Client::Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool ok, const std::string& pathOrError)> done)
    {
        AskDone("fetch", PackArgs(fingerprint, relative), {}, std::move(done));
    }

    void Client::Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress)
    {
        Fields args = PackArgs(fingerprint);
        const Fields list = PackTexts(std::move(paths));
        args.insert(args.end(), list.begin(), list.end());
        auto failed = [](const std::string& why) {
            SendProgress end;
            end.finished = true;
            end.error = why;
            return end;
        };
        Ask("send", std::move(args), {},
            Pending{[progress, failed](const Message& reply) {
                        if (std::optional<SendProgress> told = Unpack<SendProgress>(reply.args))
                        {
                            progress(*told);
                        }
                        else if (reply.kind == "RES")
                        {
                            progress(failed("The Gibson service answered in a way this desktop does not read."));
                        }
                    },
                [progress, failed](const std::string& why) { progress(failed(why)); }});
    }

    void Client::SendUpdate(const std::string& fingerprint, const std::string& archive, std::function<void(bool ok, const std::string& error)> done)
    {
        AskDone("sendupdate", PackArgs(fingerprint, archive), {}, std::move(done));
    }

    void Client::FetchPrismMesh(const std::string& fingerprint, const std::string& key,
        std::function<void(bool ok, std::vector<uint8_t> mesh, const std::string& error)> done)
    {
        Ask("prismmesh", PackArgs(fingerprint, key), {},
            Pending{[done](const Message& reply) {
                        bool ok = false;
                        std::string error;
                        if (!ReadArgs(reply.args, ok, error))
                        {
                            done(false, {}, "The Gibson service answered in a way this desktop does not read.");
                            return;
                        }
                        done(ok, std::vector<uint8_t>(reply.body.begin(), reply.body.end()), error);
                    },
                [done](const std::string& why) { done(false, {}, why); }});
    }

    void Client::SetPeerPrism(const std::string& fingerprint, const std::string& key, std::vector<uint8_t> mesh,
        std::function<void(bool ok, const std::string& error)> done)
    {
        AskDone("setprism", PackArgs(fingerprint, key), BytesOf(mesh), std::move(done));
    }

    bool Client::StopLocalJob(const std::string& worker)
    {
        Tell("stopjob", PackArgs(worker));
        for (const PeerView& peer : m_peers)
        {
            if (!peer.self)
            {
                continue;
            }
            for (const PeerGenJob* job : RunningGenJobs(peer))
            {
                if (worker.empty() || job->worker == worker || (job->worker.empty() && job == RunningGenJobs(peer).front()))
                {
                    return m_ready;
                }
            }
        }
        return false;
    }

    bool Client::StopLocalJobByKey(const std::string& key)
    {
        Tell("stopjobkey", PackArgs(key));
        for (const PeerView& peer : m_peers)
        {
            if (!peer.self)
            {
                continue;
            }
            for (const PeerGenJob* job : RunningGenJobs(peer))
            {
                if (job->key == key)
                {
                    return m_ready;
                }
            }
        }
        return false;
    }

    void Client::CancelJob(const std::string& fingerprint, const std::string& id, std::function<void(bool ok, const std::string& error)> done)
    {
        AskDone("canceljob", PackArgs(fingerprint, id), {}, std::move(done));
    }

    void Client::OpenExec(const std::string& fingerprint, ExecRequest request,
        std::function<void(std::shared_ptr<ExecStream> stream, const std::string& error)> done)
    {
        Fields args = PackArgs(fingerprint);
        const Fields packed = Pack(request);
        args.insert(args.end(), packed.begin(), packed.end());
        m_pool.Spawn([this, args = std::move(args), done = std::move(done)]() mutable {
            auto fail = [this, done](const std::string& why) { OnMain(m_alive, [done, why] { done(nullptr, why); }); };
            const int fd = ConnectLocal(m_path);
            if (fd < 0)
            {
                fail(NotRunning);
                return;
            }
            std::unique_ptr<Channel> channel = LocalChannel(fd);
            Message reply;
            channel->SetReadDeadline(g_get_monotonic_time() + ExecAnswerUs);
            if (!WriteMessage(*channel, Message{"EXEC", 0, "exec", std::move(args), {}}) || !ReadMessage(*channel, reply))
            {
                fail(WentAway);
                return;
            }
            channel->SetReadDeadline(0);
            std::string error;
            if (!ReadArgs(reply.args, error))
            {
                fail("The Gibson service answered in a way this desktop does not read.");
                return;
            }
            if (!error.empty())
            {
                fail(error);
                return;
            }
            auto stream = std::make_shared<ExecStream>(TrackedChannel(m_tracker, std::move(channel)));
            OnMain(m_alive, [done, stream] { done(stream, {}); });
        });
    }

    void Client::Show(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(bool ok, const std::string& error)> done)
    {
        Fields args = PackArgs(fingerprint);
        const Fields list = PackTexts(std::move(paths));
        args.insert(args.end(), list.begin(), list.end());
        AskDone("show", std::move(args), {}, std::move(done));
    }

    void Client::StopShow(const std::string& fingerprint, std::function<void(bool ok, const std::string& error)> done)
    {
        AskDone("stopshow", PackArgs(fingerprint), {}, std::move(done));
    }

    void Client::ControlShow(const std::string& fingerprint, const std::string& command, std::function<void(bool ok, const std::string& error)> done)
    {
        AskDone("controlshow", PackArgs(fingerprint, command), {}, std::move(done));
    }
}
