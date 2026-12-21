#include "Sharing.h"

#include "WebTerminals.h"
#include "FrameLoop.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "Config.h"
#include "ShowPlayer.h"
#include "Window.h"
#include "sharing/ShareFiles.h"
#include "sharing/ShareNotifier.h"
#include "sharing/ShowPreview.h"
#include "SelfStats.h"
#include "ShareUri.h"
#include "Show.h"
#include "WorldEntries.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <iostream>
#include <memory>

namespace Gibson
{
    Sharing::Sharing(AppContext& app)
        : m_app{app}
        , m_host{app}
        , m_notifier{app, m_host}
        , m_doors{app, m_host, m_directory, m_notifier}
        , m_remote{app, m_host, m_directory, m_notifier}
        , m_runs{app, m_host, m_directory, m_notifier}
        , m_updates{app, m_host, m_directory, m_notifier}
        , m_workers{app, m_host, m_notifier}
        , m_prisms{app, m_host, m_notifier}
        , m_hostActions{app, m_host, m_directory, m_notifier}
    {
    }

    Sharing::~Sharing()
    {
        CloseShowPlayer();
        m_previewGate->open = false;
        m_app.world.SetChanged({});
        m_app.fs.lister.SetRemote({});
        m_runs.CloseAll();
        m_host.Stop();
    }

    void Sharing::MoveIsland(const std::string& fingerprint, float x, float z)
    {
        if (ShareApi* service = m_host.Service())
        {
            service->SetIslandPlace(fingerprint, x, z);
        }
    }

    void Sharing::LockIsland(const std::string& fingerprint, bool locked)
    {
        if (ShareApi* service = m_host.Service())
        {
            service->SetIslandLocked(fingerprint, locked);
        }
    }

    void Sharing::Start()
    {
        ShareCallbacks callbacks;
        callbacks.peersChanged = [this](std::vector<PeerView> peers) { OnPeers(std::move(peers)); };
        callbacks.received = [this](const std::string& sender, int count, const std::string& folder) { m_notifier.OnReceived(sender, count, folder); };
        callbacks.remoteRun = [this](const std::string& sender, const std::string& name) { m_notifier.OnRemoteRun(sender, name); };
        callbacks.showing = [this](const std::string& sender, const std::string& summary) { m_notifier.OnShowing(sender, summary); };
        // On Linux the shell extension shows every running job's notification (extension/jobs.js).
#ifndef __linux__
        callbacks.generating = [this](const std::string& job, const std::string& sender, const std::string& label) {
            m_notifier.OnGenerating(job, sender, label);
        };
        callbacks.genProgress = [this](const std::string& job, const std::string& sender, const std::string& label, float progress,
                                    const std::string& message) { m_notifier.OnGenProgress(job, sender, label, progress, message); };
        callbacks.genEnded = [this](const std::string& job, const std::string& sender, const std::string& label, const std::string& outcome) {
            m_notifier.OnGenEnded(job, sender, label, outcome);
        };
#endif
        callbacks.updateReceived = [this](const std::string& sender, const std::string& archive, bool needsApproval) {
            m_updates.OnReceived(sender, archive, needsApproval);
        };
        callbacks.prismSet = [this](const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh) {
            m_prisms.OnSet(sender, key, mesh);
        };
        callbacks.watchedChanged = [this](bool) { m_app.marks->ApplyRunning(); };
        callbacks.shareChanged = [this](const std::string& fingerprint) {
            const Folder& here = m_app.navigator->Stack().back();
            const auto ref = ParseShareUri(here.uri);
            if (ref && ref->fingerprint == fingerprint && !m_app.navigator->Busy())
            {
                m_app.navigator->Refresh();
            }
        };
        if (!m_host.Start(std::move(callbacks)))
        {
            return;
        }
        m_app.fs.lister.SetRemote([this](const std::string& uri, bool showHidden, int maxItems, DirectoryLister::Listed done) {
            return m_remote.ListRemote(uri, showHidden, maxItems, std::move(done));
        });
        m_notifier.Start();
        m_prisms.Start();
        m_app.world.SetChanged([this] { PushSharedCommands(); });
        PushSharedCommands();
        SetWatching(!m_app.paused);
        OnPeers(m_host.Service()->Peers());
    }

    void Sharing::PublishWeb()
    {
        if (!m_app.web)
        {
            return;
        }
        std::vector<PeerView> peers = m_directory.All();
        for (PeerView& peer : peers)
        {
            if (peer.self && m_selfStats.known)
            {
                peer.stats = m_selfStats;
            }
        }
        m_app.web->SetPeers(peers);
    }

    void Sharing::SetWebPort(uint16_t port)
    {
        if (m_host.Service())
        {
            m_host.Service()->SetLocalWebPort(port);
        }
        PublishWeb();
    }

    void Sharing::OnSnapshot(const SystemSnapshot& snapshot)
    {
        m_selfStats = StatsFromSnapshot(snapshot);
        if (ShareApi* service = m_host.Service())
        {
            // In low power mode the interfaces are neither read nor told.
            m_stats.Publish(*service, snapshot, m_app.services, !m_app.config.lowPower);
        }
        PublishWeb();
    }

    void Sharing::PushSharedCommands()
    {
        ShareApi* service = m_host.Service();
        if (service == nullptr)
        {
            return;
        }
        std::vector<PeerCommand> commands;
        for (const WorldObject& object : m_app.world.Objects())
        {
            if (object.kind == ObjectKinds::Command && object.shared && commands.size() < MaxSharedCommands)
            {
                commands.push_back({object.id, object.name, object.command, object.cwd});
            }
        }
        service->SetSharedCommands(std::move(commands));
    }

    void Sharing::SetWatching(bool watching)
    {
        if (m_host.Service())
        {
            m_host.Service()->SetWatching(watching);
        }
    }

    void Sharing::OnPeers(std::vector<PeerView> peers)
    {
        // Leaves a remote room whose computer is gone.
        const Folder& here = m_app.navigator->Stack().back();
        if (const auto ref = ParseShareUri(here.uri))
        {
            const PeerView* peer = nullptr;
            for (const PeerView& candidate : peers)
            {
                if (candidate.fingerprint == ref->fingerprint)
                {
                    peer = &candidate;
                }
            }
            if ((peer == nullptr || !Reachable(*peer)) && !m_app.navigator->Busy())
            {
                m_app.navigator->LeavePeer();
            }
            else if (peer != nullptr && ref->path.empty() && !m_app.navigator->Busy())
            {
                // The commands at the top of its room changed.
                const PeerView* before = m_directory.Find(ref->fingerprint);
                if (before != nullptr && before->commands != peer->commands)
                {
                    m_app.navigator->Refresh();
                }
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
        m_directory.Set(peers);
        m_prisms.OnPeers(peers);
        m_app.landscape.SetPeers(std::move(peers));
        PublishWeb();
        m_app.frames->Ambient();
    }

    void Sharing::Register(ActionRegistry& actions)
    {
        m_doors.Register(actions);
        m_remote.Register(actions);
        m_runs.Register(actions);
        m_updates.Register(actions);
        m_workers.Register(actions);
        m_prisms.Register(actions);
        m_hostActions.Register(actions);
        actions.Add("toggle-remote-commands", [this](const std::string&) { ToggleRemoteCommands(); });
        actions.Add("show-stop", [this](const std::string& uri) { StopShow(uri); });
        actions.Add("show-open", [this](const std::string& uri) { PickShow(uri); });
        const std::pair<const char*, const char*> controls[] = {{"show-pause", "pause"}, {"show-next", "next"}, {"show-previous", "previous"},
            {"show-forward", "forward"}, {"show-back", "back"}, {"show-subtitles", "subtitles"}};
        for (const auto& [action, command] : controls)
        {
            actions.Add(action, [this, command = std::string(command)](const std::string& uri) { ControlShow(uri, command); });
        }
    }

    void Sharing::ShowFiles(const std::string& fingerprint, const std::vector<std::string>& items)
    {
        ShareApi* service = m_host.Service();
        if (service == nullptr)
        {
            return;
        }
        const std::vector<std::string> paths = FilePaths(items);
        OfferPreview(fingerprint, paths);
        RememberClip(fingerprint, paths);
        const int epoch = ++m_showEpoch[fingerprint];
        service->Show(fingerprint, paths, [this, alive = m_host.Alive(), fingerprint, epoch](bool ok, const std::string& error) {
            if (!alive.lock() || m_showEpoch[fingerprint] != epoch)
            {
                return;
            }
            if (!ok)
            {
                m_showing.erase(fingerprint);
                m_notifier.Note("Could not show", error, {}, nullptr);
                ClearPreview(fingerprint);
                ForgetClip(fingerprint);
                return;
            }
            m_showing.insert(fingerprint);
        });
    }

    void Sharing::PickShow(const std::string& uri)
    {
        const auto fingerprint = ParseShowUri(uri);
        if (!fingerprint || m_app.window == nullptr)
        {
            return;
        }
        struct Pending
        {
            Sharing* self;
            std::string fingerprint;
            std::weak_ptr<int> alive;
        };
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, "Show on the Screen");
        gtk_file_dialog_set_accept_label(dialog, "_Show");
        GtkFileFilter* media = gtk_file_filter_new();
        gtk_file_filter_set_name(media, "Images and videos");
        const char* mediaMimes[] = {"image/png", "image/jpeg", "image/gif", "image/webp", "image/bmp", "image/tiff", "image/svg+xml", "image/avif",
            "image/heif", "video/mp4", "video/webm", "video/x-matroska", "video/quicktime", "video/ogg", "video/x-msvideo", "video/mpeg", nullptr};
        // One at a time: gtk_file_filter_add_mime_types is newer than the GTK 4 some computers have.
        for (const char* const* mime = mediaMimes; *mime != nullptr; ++mime)
        {
            gtk_file_filter_add_mime_type(media, *mime);
        }
        const char* suffixes[] = {"heic", "mkv", "mov", "webm", "mp4", "png", "jpg", "jpeg", "gif", "webp"};
        for (const char* suffix : suffixes)
        {
            gtk_file_filter_add_suffix(media, suffix);
        }
        GtkFileFilter* all = gtk_file_filter_new();
        gtk_file_filter_set_name(all, "All files");
        gtk_file_filter_add_pattern(all, "*");
        GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
        g_list_store_append(filters, media);
        g_list_store_append(filters, all);
        gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
        gtk_file_dialog_set_default_filter(dialog, media);
        g_object_unref(media);
        g_object_unref(all);
        g_object_unref(filters);
        auto* pending = new Pending{this, *fingerprint, m_host.Alive()};
        gtk_file_dialog_open_multiple(dialog, m_app.window->Gtk(), nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<Pending> pending{static_cast<Pending*>(data)};
            g_autoptr(GListModel) files = gtk_file_dialog_open_multiple_finish(GTK_FILE_DIALOG(source), result, nullptr);
            if (files == nullptr || !pending->alive.lock())
            {
                return;
            }
            std::vector<std::string> items;
            const guint count = g_list_model_get_n_items(files);
            for (guint i = 0; i < count; ++i)
            {
                g_autoptr(GFile) file = G_FILE(g_list_model_get_item(files, i));
                g_autofree char* item = g_file_get_uri(file);
                if (item != nullptr)
                {
                    items.emplace_back(item);
                }
            }
            if (!items.empty())
            {
                pending->self->ShowFiles(pending->fingerprint, items);
            }
        }, pending);
        g_object_unref(dialog);
    }

    void Sharing::OfferPreview(const std::string& fingerprint, const std::vector<std::string>& paths)
    {
        const int epoch = ++m_previewEpoch[fingerprint];
        const std::string source = ShowPreviewSource(paths);
        if (source.empty())
        {
            m_app.landscape.SetShowPreview(fingerprint, {});
            return;
        }
        if (ShowPreviewIsImage(source))
        {
            m_app.landscape.SetShowPreview(fingerprint, source);
            return;
        }
        m_app.landscape.SetShowPreview(fingerprint, {});
        GrabPreviewFrame(fingerprint, source, epoch);
    }

    void Sharing::GrabPreviewFrame(const std::string& fingerprint, const std::string& media, int epoch)
    {
        g_autofree char* ffmpeg = g_find_program_in_path("ffmpeg");
        if (ffmpeg == nullptr)
        {
            return;
        }
        constexpr int PreviewFolderMode = 0700;
        const std::string jpeg = ShowPreviewPath(fingerprint + "." + std::to_string(epoch));
        g_autofree char* directory = g_path_get_dirname(jpeg.c_str());
        if (g_mkdir_with_parents(directory, PreviewFolderMode) != 0)
        {
            return;
        }
        const std::vector<std::string> argv = ShowFrameArgv(media, jpeg);
        std::vector<char*> args;
        args.reserve(argv.size() + 1);
        for (const std::string& arg : argv)
        {
            args.push_back(const_cast<char*>(arg.c_str()));
        }
        args.push_back(nullptr);
        GPid pid = 0;
        const GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL);
        if (!g_spawn_async(nullptr, args.data(), nullptr, flags, nullptr, nullptr, &pid, nullptr) || pid == 0)
        {
            return;
        }
        struct Job
        {
            std::shared_ptr<PreviewGate> gate;
            Sharing* self{};
            std::string fingerprint;
            std::string jpeg;
            int epoch{};
        };
        auto* job = new Job{m_previewGate, this, fingerprint, jpeg, epoch};
        g_child_watch_add(pid, [](GPid child, gint, gpointer data) {
            auto* done = static_cast<Job*>(data);
            g_spawn_close_pid(child);
            if (done->gate->open)
            {
                done->self->FinishPreview(done->fingerprint, done->epoch, done->jpeg);
            }
            delete done;
        }, job);
    }

    void Sharing::FinishPreview(const std::string& fingerprint, int epoch, const std::string& jpeg)
    {
        const auto current = m_previewEpoch.find(fingerprint);
        if (current == m_previewEpoch.end() || current->second != epoch)
        {
            return;
        }
        if (g_file_test(jpeg.c_str(), G_FILE_TEST_IS_REGULAR) != 0)
        {
            m_app.landscape.SetShowPreview(fingerprint, jpeg);
        }
    }

    void Sharing::ClearPreview(const std::string& fingerprint)
    {
        ++m_previewEpoch[fingerprint];
        m_app.landscape.SetShowPreview(fingerprint, {});
    }

    void Sharing::StopShow(const std::string& uri)
    {
        ShareApi* service = m_host.Service();
        const auto fingerprint = ParseShowUri(uri);
        if (service == nullptr || !fingerprint)
        {
            return;
        }
        const int epoch = ++m_showEpoch[*fingerprint];
        m_showing.erase(*fingerprint);
        service->StopShow(*fingerprint, [this, alive = m_host.Alive(), fingerprint = *fingerprint, epoch](bool ok, const std::string& error) {
            if (!alive.lock() || m_showEpoch[fingerprint] != epoch)
            {
                return;
            }
            if (!ok)
            {
                m_showing.insert(fingerprint);
                m_notifier.Note("Could not stop showing", error, {}, nullptr);
                return;
            }
            ClearPreview(fingerprint);
            ForgetClip(fingerprint);
        });
    }

    void Sharing::OpenPlayer(const std::string& uri, double x, double y)
    {
        const auto fingerprint = ParseShowUri(uri);
        if (!fingerprint || m_app.window == nullptr)
        {
            return;
        }
        ShowClip clip;
        clip.uri = uri;
        const std::string name = m_directory.NameOf(*fingerprint);
        clip.title = name.empty() ? "Screen" : name;
        const auto found = m_clips.find(*fingerprint);
        if (found != m_clips.end())
        {
            clip.files = found->second;
        }
        OpenShowPlayer(
            m_app.window->Overlay(), x, y, clip, [this, uri](const std::string& command) { ControlShow(uri, command); }, [this, uri] { PickShow(uri); }, [this] {
                if (m_app.window != nullptr)
                {
                    gtk_widget_grab_focus(m_app.window->Area());
                }
            });
    }

    void Sharing::RememberClip(const std::string& fingerprint, const std::vector<std::string>& paths)
    {
        m_clips[fingerprint] = ShowPreviewMedia(paths);
        ShowClip clip;
        clip.uri = std::string(ShowScheme) + fingerprint;
        const std::string name = m_directory.NameOf(fingerprint);
        clip.title = name.empty() ? "Screen" : name;
        clip.files = m_clips[fingerprint];
        RefreshShowPlayer(clip);
    }

    void Sharing::ForgetClip(const std::string& fingerprint)
    {
        m_clips.erase(fingerprint);
        CloseShowPlayerFor(std::string(ShowScheme) + fingerprint);
    }

    void Sharing::ControlShow(const std::string& uri, const std::string& command)
    {
        ShareApi* service = m_host.Service();
        const auto fingerprint = ParseShowUri(uri);
        if (service == nullptr || !fingerprint)
        {
            return;
        }
        service->ControlShow(*fingerprint, command, [this, alive = m_host.Alive()](bool ok, const std::string& error) {
            if (!ok && alive.lock())
            {
                m_notifier.Note("Could not control the showing", error, {}, nullptr);
            }
        });
    }

    void Sharing::ToggleRemoteCommands()
    {
        ShareApi* service = m_host.Service();
        if (!service)
        {
            return;
        }
        auto apply = [this, service](bool on) {
            service->SetRemoteCommands(on);
            m_app.config.remoteCommands = on;
            if (!Config::SaveRemoteCommands(on))
            {
                std::cerr << "cannot save remote-commands to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
        };
        if (service->RemoteCommands())
        {
            apply(false);
            return;
        }
        // Turning it on is the risky way round: any paired computer then runs anything here, as this user.
        ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Allow remote commands?",
            "Every computer paired with this one will be able to run any command here, as you. Turn it on only if you trust them all.",
            {"Cancel", "Allow"}, nullptr, [apply, alive = m_host.Alive()](int chosen) {
                if (chosen == 1 && alive.lock())
                {
                    apply(true);
                }
            });
    }
}
