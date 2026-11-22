#include "Sharing.h"

#include "FrameLoop.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "Config.h"
#include "Window.h"
#include "sharing/ShareNotifier.h"
#include "SelfStats.h"
#include "ShareUri.h"
#include "WorldEntries.h"

#include "HostFiles.h"

#include <glib.h>

#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr double InstalledRecheckSeconds = 60.0;
    }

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
    {
    }

    Sharing::~Sharing()
    {
        m_app.world.SetChanged({});
        m_app.fs.lister.SetRemote({});
        m_runs.CloseAll();
        m_host.Stop();
    }

    void Sharing::Start()
    {
        ShareCallbacks callbacks;
        callbacks.peersChanged = [this](std::vector<PeerView> peers) { OnPeers(std::move(peers)); };
        callbacks.askPairing = [this](const PairPrompt& prompt, std::function<void(bool)> answer) { m_notifier.AskToPair(prompt, std::move(answer)); };
        callbacks.received = [this](const std::string& sender, int count, const std::string& folder) { m_notifier.OnReceived(sender, count, folder); };
        callbacks.remoteRun = [this](const std::string& sender, const std::string& name) { m_notifier.OnRemoteRun(sender, name); };
        callbacks.generating = [this](const std::string& job, const std::string& sender, const std::string& label) {
            m_notifier.OnGenerating(job, sender, label);
        };
        callbacks.genProgress = [this](const std::string& job, const std::string& sender, const std::string& label, float progress,
                                    const std::string& message) { m_notifier.OnGenProgress(job, sender, label, progress, message); };
        callbacks.genEnded = [this](const std::string& job, const std::string& sender, const std::string& label, const std::string& outcome) {
            m_notifier.OnGenEnded(job, sender, label, outcome);
        };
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

    void Sharing::OnSnapshot(const SystemSnapshot& snapshot)
    {
        ShareService* service = m_host.Service();
        if (!service)
        {
            return;
        }
        PeerStats next = StatsFromSnapshot(snapshot);
        if (service->BeingWatched())
        {
            const double now = static_cast<double>(g_get_monotonic_time()) / G_USEC_PER_SEC;
            if (m_installedCheckedAt <= 0 || now - m_installedCheckedAt >= InstalledRecheckSeconds)
            {
                HostFiles files;
                m_installedPorts = m_app.services.InstalledPorts(files);
                m_installedCheckedAt = now;
            }
        }
        ApplyPorts(next, snapshot, m_installedPorts);
        // Changes only when a listener comes or goes; sent only then.
        service->SetLocalPortNames(PortNames(next, snapshot, m_app.services));
        if (WorthSending(m_sent, next))
        {
            m_sent = next;
            service->SetLocalStats(std::move(next));
        }
    }

    void Sharing::PushSharedCommands()
    {
        ShareService* service = m_host.Service();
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
        actions.Add("toggle-remote-commands", [this](const std::string&) { ToggleRemoteCommands(); });
    }

    void Sharing::ToggleRemoteCommands()
    {
        ShareService* service = m_host.Service();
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
