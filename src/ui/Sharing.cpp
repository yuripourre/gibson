#include "Sharing.h"

#include "FrameLoop.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "Names.h"
#include "SelfStats.h"
#include "ShareUri.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr const char* TestModeVariable = "GIBSON_SHARE_TEST";
        constexpr const char* AppFolder = "gibson";
        constexpr const char* LockFile = "share.lock";
        constexpr mode_t PrivateFolderMode = 0700;
        constexpr mode_t PrivateFileMode = 0600;
        constexpr size_t MaxOpenHandlers = 32;
        constexpr unsigned HandlerLifetimeSeconds = PairPromptSeconds + 5;
        constexpr const char* AcceptAction = "accept";
        constexpr const char* DeclineAction = "decline";
        constexpr const char* ShowAction = "show";
        constexpr int FirstButton = 0;
        constexpr int FirstAction = 1;

        std::string PathUri(const std::string& path)
        {
            g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
            g_autofree char* uri = g_file_get_uri(file);
            return uri;
        }

        std::string UserPath(const char* base, const char* tail)
        {
            g_autofree char* path = g_build_filename(base, tail, nullptr);
            return path;
        }

        // The lock that makes one Gibson the owner of an identity: two sharing
        // from the same data folder would fight over the certificate, the
        // peers file and the share.
        int TakeLock(const std::string& dataFolder)
        {
            g_mkdir_with_parents(dataFolder.c_str(), PrivateFolderMode);
            g_autofree char* path = g_build_filename(dataFolder.c_str(), LockFile, nullptr);
            const int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, PrivateFileMode);
            if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0)
            {
                close(fd);
                return -1;
            }
            return fd;
        }

        std::vector<std::string> FilePaths(const std::vector<std::string>& items)
        {
            std::vector<std::string> paths;
            for (const std::string& item : items)
            {
                g_autoptr(GFile) file = g_file_new_for_uri(item.c_str());
                if (g_autofree char* path = g_file_get_path(file))
                {
                    paths.push_back(path);
                }
            }
            return paths;
        }

        std::string GuessMime(const std::string& name)
        {
            gboolean uncertain = FALSE;
            g_autofree char* type = g_content_type_guess(name.c_str(), nullptr, 0, &uncertain);
            g_autofree char* mime = type ? g_content_type_get_mime_type(type) : nullptr;
            return mime ? mime : "";
        }

        struct AlertJob
        {
            std::function<void(int)> chosen;
        };
    }

    void ShowAlert(GtkWindow* parent, const std::string& title, const std::string& detail, const std::vector<std::string>& buttons,
        GCancellable* cancel, std::function<void(int)> chosen)
    {
        GtkAlertDialog* dialog = gtk_alert_dialog_new("%s", title.c_str());
        gtk_alert_dialog_set_detail(dialog, detail.c_str());
        std::vector<const char*> labels;
        for (const std::string& button : buttons)
        {
            labels.push_back(button.c_str());
        }
        labels.push_back(nullptr);
        gtk_alert_dialog_set_buttons(dialog, labels.data());
        gtk_alert_dialog_set_cancel_button(dialog, FirstButton);
        gtk_alert_dialog_set_default_button(dialog, static_cast<int>(buttons.size()) - 1);
        auto* job = new AlertJob{std::move(chosen)};
        gtk_alert_dialog_choose(dialog, parent, cancel,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<AlertJob> job{static_cast<AlertJob*>(data)};
                g_autoptr(GError) error = nullptr;
                const int index = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, &error);
                if (job->chosen)
                {
                    job->chosen(error ? -1 : index);
                }
            },
            job);
        g_object_unref(dialog);
    }

    Sharing::Sharing(AppContext& app)
        : m_app{app}
    {
    }

    Sharing::~Sharing()
    {
        m_alive.reset();
        m_app.lister.SetRemote({});
        m_service.reset();
        if (m_lock >= 0)
        {
            close(m_lock);
        }
    }

    void Sharing::Start()
    {
        if (!m_app.config.sharing)
        {
            return;
        }
        const std::string dataFolder = UserPath(g_get_user_data_dir(), AppFolder);
        m_lock = TakeLock(dataFolder);
        if (m_lock < 0)
        {
            std::cerr << "sharing: another Gibson of this user is already sharing" << std::endl;
            return;
        }
        ShareSettings settings;
        settings.dataFolder = dataFolder;
        g_autofree char* peersFolder = g_build_filename(g_get_user_config_dir(), AppFolder, nullptr);
        settings.peersFile = UserPath(peersFolder, "peers.ini");
        settings.shareFolder = m_app.config.share;
        g_autofree char* cache = g_build_filename(g_get_user_cache_dir(), AppFolder, "share", nullptr);
        settings.cacheFolder = cache;
        settings.testMode = g_getenv(TestModeVariable) != nullptr;

        ShareCallbacks callbacks;
        callbacks.peersChanged = [this](std::vector<PeerView> peers) { OnPeers(std::move(peers)); };
        callbacks.askPairing = [this](const PairPrompt& prompt, std::function<void(bool)> answer) { AskToPair(prompt, std::move(answer)); };
        callbacks.received = [this](const std::string& sender, int count, const std::string& folder) { OnReceived(sender, count, folder); };
        callbacks.watchedChanged = [this](bool) { m_app.marks->ApplyRunning(); };
        callbacks.shareChanged = [this](const std::string& fingerprint) {
            const Folder& here = m_app.navigator->Stack().back();
            const auto ref = ParseShareUri(here.uri);
            if (ref && ref->fingerprint == fingerprint && !m_app.navigator->Busy())
            {
                m_app.navigator->Refresh();
            }
        };
        m_service = std::make_unique<ShareService>(std::move(settings), std::move(callbacks));
        if (!m_service->Start())
        {
            m_service.reset();
            return;
        }
        m_app.lister.SetRemote([this](const std::string& uri, bool showHidden, int maxItems, DirectoryLister::Listed done) {
            return ListRemote(uri, showHidden, maxItems, std::move(done));
        });
        m_notifications.Start([this](uint32_t id, const std::string& action) {
            const auto handler = m_handlers.find(id);
            if (handler != m_handlers.end())
            {
                auto run = std::move(handler->second);
                m_handlers.erase(handler);
                if (run)
                {
                    run(action);
                }
            }
        });
        SetWatching(!m_app.paused);
        OnPeers(m_service->Peers());
    }

    void Sharing::OnSnapshot(const SystemSnapshot& snapshot)
    {
        if (!m_service)
        {
            return;
        }
        PeerStats next = StatsFromSnapshot(snapshot);
        if (WorthSending(m_sent, next))
        {
            m_sent = next;
            m_service->SetLocalStats(std::move(next));
        }
    }

    void Sharing::SetWatching(bool watching)
    {
        if (m_service)
        {
            m_service->SetWatching(watching);
        }
    }

    void Sharing::OnPeers(std::vector<PeerView> peers)
    {
        // Leaves a remote room whose computer is gone.
        const Folder& here = m_app.navigator->Stack().back();
        if (const auto ref = ParseShareUri(here.uri))
        {
            const auto peer = std::find_if(peers.begin(), peers.end(), [&](const PeerView& p) { return p.fingerprint == ref->fingerprint; });
            if ((peer == peers.end() || !Reachable(*peer)) && !m_app.navigator->Busy())
            {
                m_app.navigator->LeavePeer();
            }
        }
        if (m_app.options.windowed)
        {
            // For development and the end-to-end checks: what the doors show.
            std::cout << "peers:";
            for (const PeerView& peer : peers)
            {
                std::cout << " [" << peer.name << " " << PeerStateText(peer) << (peer.paired ? " paired" : "");
                if (peer.stats.known)
                {
                    std::cout << " cpu=" << peer.stats.cpuPercent << "% mem=" << static_cast<int>(peer.stats.memUsed / 1e6) << "/"
                              << static_cast<int>(peer.stats.memTotal / 1e6) << "MB disks=" << peer.stats.disks.size();
                }
                std::cout << "]";
            }
            std::cout << std::endl;
        }
        m_peers = peers;
        m_app.landscape.SetPeers(std::move(peers));
        m_app.frames->Ambient();
    }

    std::string Sharing::PeerName(const std::string& fingerprint) const
    {
        for (const PeerView& peer : m_peers)
        {
            if (peer.fingerprint == fingerprint)
            {
                return peer.name;
            }
        }
        return ShortFingerprint(fingerprint);
    }

    bool Sharing::IsSelf(const std::string& fingerprint) const
    {
        return m_service && m_service->Fingerprint() == fingerprint;
    }

    std::string Sharing::OwnShareUri() const
    {
        return m_service ? PathUri(m_service->ShareFolder()) : std::string();
    }

    // ----- Doors -----

    void Sharing::OpenDoor(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        if (!m_service || !ref)
        {
            return;
        }
        if (IsSelf(ref->fingerprint))
        {
            m_app.navigator->GoToFolder(OwnShareUri());
            return;
        }
        const std::string fingerprint = ref->fingerprint;
        if (!m_service->IsPaired(fingerprint))
        {
            Pair(fingerprint, [this, fingerprint] { m_app.navigator->GoToPeer(fingerprint, {}); });
            return;
        }
        const auto peer = std::find_if(m_peers.begin(), m_peers.end(), [&](const PeerView& p) { return p.fingerprint == fingerprint; });
        if (peer != m_peers.end() && Reachable(*peer))
        {
            m_app.navigator->GoToPeer(fingerprint, {});
        }
    }

    void Sharing::PairDoor(const std::string& uri)
    {
        if (const auto ref = ParseShareUri(uri); ref && m_service && !IsSelf(ref->fingerprint) && !m_service->IsPaired(ref->fingerprint))
        {
            Pair(ref->fingerprint, [] {});
        }
    }

    void Sharing::ForgetDoor(const std::string& uri)
    {
        if (const auto ref = ParseShareUri(uri); ref && m_service && !IsSelf(ref->fingerprint))
        {
            m_service->Forget(ref->fingerprint);
        }
    }

    void Sharing::BlockDoor(const std::string& uri)
    {
        if (const auto ref = ParseShareUri(uri); ref && m_service && !IsSelf(ref->fingerprint))
        {
            m_service->Block(ref->fingerprint);
        }
    }

    void Sharing::Pair(const std::string& fingerprint, std::function<void()> paired)
    {
        const std::string name = PeerName(fingerprint);
        // The code appears once the other computer has been asked; the same
        // code shows there, and only a match is worth accepting.
        auto cancel = std::shared_ptr<GCancellable>(g_cancellable_new(), [](GCancellable* c) { g_object_unref(c); });
        auto shown = std::make_shared<bool>(false);
        m_service->Pair(fingerprint, [this, name, paired = std::move(paired), cancel, shown, alive = std::weak_ptr<int>(m_alive)](
                                         const PairProgress& progress) {
            if (alive.expired())
            {
                return;
            }
            if (!progress.finished)
            {
                if (!progress.code.empty() && !*shown)
                {
                    *shown = true;
                    ShowAlert(m_app.window->Gtk(), "Pairing with " + name,
                        "Check that “" + name + "” shows this code, and accept there:\n\n" + progress.code, {"Close"}, cancel.get(), nullptr);
                }
                return;
            }
            g_cancellable_cancel(cancel.get());
            if (progress.accepted)
            {
                paired();
                return;
            }
            ShowAlert(m_app.window->Gtk(), "Not paired with " + name,
                progress.error.empty() ? name + " did not accept." : SanitizeText(progress.error, MaxNameBytes), {"Close"}, nullptr, nullptr);
        });
    }

    void Sharing::AskToPair(const PairPrompt& prompt, std::function<void(bool)> answer)
    {
        const std::string name = SanitizeText(prompt.name, MaxPeerNameBytes);
        const std::string body = "Code " + prompt.code + ". Accept only if this computer shows the same code. Paired computers can browse "
            "your shared folder and send you files.";
        auto reply = std::make_shared<std::function<void(bool)>>(std::move(answer));
        Note("“" + name + "” wants to pair", body, {{AcceptAction, "Pair"}, {DeclineAction, "Decline"}},
            [reply](const std::string& action) { (*reply)(action == AcceptAction); });
    }

    void Sharing::OnReceived(const std::string& sender, int count, const std::string& folder)
    {
        const std::string name = SanitizeText(sender, MaxPeerNameBytes);
        const std::string what = count == 1 ? "1 file" : std::to_string(count) + " files";
        Note("Files from " + name, what + " saved in your shared folder.", {{ShowAction, "Show"}},
            [this, folder](const std::string& action) {
                if (action == ShowAction)
                {
                    m_app.navigator->GoToFolder(PathUri(folder));
                }
            });
    }

    void Sharing::Note(const std::string& title, const std::string& body, std::vector<std::pair<std::string, std::string>> actions,
        std::function<void(const std::string& action)> chosen)
    {
        std::vector<std::string> flat;
        for (const auto& [id, label] : actions)
        {
            flat.push_back(id);
            flat.push_back(label);
        }
        auto handler = std::make_shared<std::function<void(const std::string&)>>(std::move(chosen));
        Notify(title, body, flat, [this, title, body, actions, handler, alive = std::weak_ptr<int>(m_alive)](bool shown, uint32_t id) {
            if (alive.expired())
            {
                return;
            }
            if (shown)
            {
                if (actions.empty() || !*handler)
                {
                    return;
                }
                if (m_handlers.size() >= MaxOpenHandlers)
                {
                    m_handlers.erase(m_handlers.begin());
                }
                m_handlers[id] = *handler;
                g_timeout_add_seconds(HandlerLifetimeSeconds, [](gpointer data) -> gboolean {
                    auto* job = static_cast<std::pair<Sharing*, std::pair<uint32_t, std::weak_ptr<int>>>*>(data);
                    if (!job->second.second.expired())
                    {
                        job->first->m_handlers.erase(job->second.first);
                    }
                    delete job;
                    return G_SOURCE_REMOVE;
                }, new std::pair<Sharing*, std::pair<uint32_t, std::weak_ptr<int>>>(this, {id, alive}));
                return;
            }
            // No notification support in the running shell: a window instead,
            // where closing it means declining.
            std::vector<std::string> buttons{"Close"};
            for (const auto& action : actions)
            {
                buttons.push_back(action.second);
            }
            ShowAlert(nullptr, title, body, buttons, nullptr, [actions, handler](int index) {
                if (!*handler)
                {
                    return;
                }
                const bool known = index >= FirstAction && index <= static_cast<int>(actions.size());
                (*handler)(known ? actions[static_cast<size_t>(index - FirstAction)].first : std::string(DeclineAction));
            });
        });
    }

    // ----- Rooms -----

    bool Sharing::ListRemote(const std::string& uri, bool showHidden, int maxItems, DirectoryLister::Listed done)
    {
        const auto ref = ParseShareUri(uri);
        if (!ref)
        {
            return false;
        }
        if (!m_service)
        {
            done(nullptr, "Sharing is off");
            return true;
        }
        const std::string peerName = PeerName(ref->fingerprint);
        m_service->List(ref->fingerprint, ref->path,
            [this, uri, showHidden, maxItems, peerName, fingerprint = ref->fingerprint, path = ref->path, done = std::move(done)](RemoteListing listing) {
                if (!listing.ok)
                {
                    done(nullptr, listing.error);
                    return;
                }
                auto result = std::make_shared<Listing>();
                result->uri = uri;
                result->name = path.empty() ? peerName : path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
                for (const RemoteItem& item : listing.items)
                {
                    if (!ValidFileName(item.name) || (!showHidden && item.name.front() == '.'))
                    {
                        continue;
                    }
                    if (static_cast<int>(result->entries.size()) >= maxItems)
                    {
                        result->truncated = true;
                        break;
                    }
                    Entry& entry = result->entries.emplace_back();
                    entry.name = item.name;
                    g_autofree char* sortKey = g_utf8_collate_key_for_filename(entry.name.c_str(), -1);
                    entry.sortKey = sortKey;
                    entry.uri = MakeShareUri(fingerprint, path.empty() ? item.name : path + "/" + item.name);
                    entry.format = m_app.formats.Match({item.directory ? std::string() : GuessMime(item.name), item.name, item.directory});
                    entry.size = static_cast<double>(item.size);
                    entry.mtime = item.mtime;
                }
                done(std::move(result), {});
            });
        return true;
    }

    void Sharing::OpenRemote(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        if (!ref || !m_service || ref->path.empty())
        {
            return;
        }
        const std::string name = ref->path.substr(ref->path.rfind('/') == std::string::npos ? 0 : ref->path.rfind('/') + 1);
        m_service->Fetch(ref->fingerprint, ref->path, [this, name, alive = std::weak_ptr<int>(m_alive)](bool ok, const std::string& pathOrError) {
            if (alive.expired())
            {
                return;
            }
            if (!ok)
            {
                Note("Could not open " + SanitizeText(name, MaxNameBytes), SanitizeText(pathOrError, MaxNameBytes), {}, nullptr);
                return;
            }
            g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
            m_app.fileOps.Open(PathUri(pathOrError), G_APP_LAUNCH_CONTEXT(context), [](const std::string& error) {
                if (!error.empty())
                {
                    std::cerr << "open failed: " << error << std::endl;
                }
            });
        });
    }

    void Sharing::SaveToPublic(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        if (!ref || !m_service || ref->path.empty())
        {
            return;
        }
        const std::string name = ref->path.substr(ref->path.rfind('/') == std::string::npos ? 0 : ref->path.rfind('/') + 1);
        const std::string folder = m_service->ShareFolder();
        m_service->Fetch(ref->fingerprint, ref->path, [this, name, folder, alive = std::weak_ptr<int>(m_alive)](bool ok, const std::string& pathOrError) {
            if (alive.expired())
            {
                return;
            }
            if (!ok)
            {
                Note("Could not save " + SanitizeText(name, MaxNameBytes), SanitizeText(pathOrError, MaxNameBytes), {}, nullptr);
                return;
            }
            const std::string target = UniqueName(name, [&](const std::string& candidate) {
                g_autofree char* path = g_build_filename(folder.c_str(), candidate.c_str(), nullptr);
                return g_file_test(path, G_FILE_TEST_EXISTS);
            });
            g_autofree char* destination = g_build_filename(folder.c_str(), target.c_str(), nullptr);
            g_autoptr(GFile) from = g_file_new_for_path(pathOrError.c_str());
            g_autoptr(GFile) to = g_file_new_for_path(destination);
            g_autoptr(GError) error = nullptr;
            if (g_file_copy(from, to, G_FILE_COPY_NONE, nullptr, nullptr, nullptr, &error))
            {
                Note("Saved " + SanitizeText(target, MaxNameBytes), "It is in your shared folder.", {}, nullptr);
            }
            else
            {
                Note("Could not save " + SanitizeText(name, MaxNameBytes), error->message, {}, nullptr);
            }
        });
    }

    void Sharing::SendTo(const std::string& uri, const std::vector<std::string>& items)
    {
        const auto ref = ParseShareUri(uri);
        std::vector<std::string> paths = FilePaths(items);
        if (!ref || !m_service || paths.empty() || IsSelf(ref->fingerprint))
        {
            return;
        }
        const std::string name = PeerName(ref->fingerprint);
        const std::string fingerprint = ref->fingerprint;
        // Drops to one computer line up in the service; the notes of the drops
        // in a line are one summary when the line empties.
        m_service->Send(fingerprint, std::move(paths), [this, name, fingerprint, alive = std::weak_ptr<int>(m_alive)](const SendProgress& progress) {
            if (alive.expired() || !progress.finished)
            {
                return;
            }
            if (!progress.ok && m_sendErrors[fingerprint].empty())
            {
                m_sendErrors[fingerprint] = SanitizeText(progress.error, MaxNameBytes);
            }
            if (!progress.queueDone)
            {
                return;
            }
            const std::string shown = SanitizeText(name, MaxPeerNameBytes);
            const std::string error = m_sendErrors[fingerprint];
            m_sendErrors.erase(fingerprint);
            const std::string files = std::to_string(progress.queueFiles) + (progress.queueFiles == 1 ? " file" : " files");
            if (progress.queueFailures == 0)
            {
                Note("Sent to " + shown, files + " arrived.", {}, nullptr);
            }
            else
            {
                Note("Could not send everything to " + shown, error + (progress.queueFiles > 0 ? " (" + files + " did arrive.)" : std::string()), {}, nullptr);
            }
        });
    }
}
