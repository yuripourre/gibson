#pragma once

#include "AppContext.h"
#include "SelfStats.h"
#include "ShellBridge.h"
#include "actions/ActionRegistry.h"
#include "sharing/DoorActions.h"
#include "sharing/HostActions.h"
#include "sharing/PeerDirectory.h"
#include "sharing/PrismModels.h"
#include "sharing/RemoteFiles.h"
#include "sharing/RemoteRuns.h"
#include "sharing/ShareHost.h"
#include "sharing/ShareNotifier.h"
#include "sharing/UpdateActions.h"
#include "sharing/WorkerActions.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // The computers around. It joins the parts that each do one thing:
    //
    //   ShareHost      the service, the identity lock, how long callbacks may live
    //   PeerDirectory  who is around, and their names
    //   ShareNotifier  notifications and dialogs: pairing requests, files received
    //   DoorActions    open, pair, forget, block
    //   RemoteFiles    other computers' rooms, opening, keeping and sending files
    //   RemoteRuns     commands running on other computers, in a terminal here
    //   UpdateActions  sending this Gibson to another computer, and building one sent to us
    //   WorkerActions  the menu of a generation worker's figure
    //
    // and answers what the service tells the app. Does nothing when sharing is
    // off in the config, or when another Gibson of the same user already shares.
    class Sharing
    {
    public:
        explicit Sharing(AppContext& app);
        ~Sharing();
        Sharing(const Sharing&) = delete;
        Sharing& operator=(const Sharing&) = delete;

        void Start();
        bool Active() const { return m_host.Active(); }
        ShareService* Service() { return m_host.Service(); }
        // The other computers running Gibson, as last told.
        const PeerDirectory& Directory() const { return m_directory; }
        // Tells the paired computers where this one serves browser terminals (0: nowhere).
        void SetWebPort(uint16_t port);

        // This computer's numbers, from the system monitor.
        void OnSnapshot(const SystemSnapshot& snapshot);
        // The window shows (or not): paired computers push their stats only then.
        void SetWatching(bool watching);
        // Another computer is watching ours, so the monitor must keep running.
        bool Watched() const { return m_host.Service() && m_host.Service()->BeingWatched(); }

        // A door was double-clicked (pairing first when needed).
        void OpenDoor(const std::string& uri) { m_doors.OpenDoor(uri); }
        void PairDoor(const std::string& uri) { m_doors.PairDoor(uri); }
        void ForgetDoor(const std::string& uri) { m_doors.ForgetDoor(uri); }
        void BlockDoor(const std::string& uri) { m_doors.BlockDoor(uri); }
        // Where another computer's island stands; remembered when paired.
        void MoveIsland(const std::string& fingerprint, float x, float z);
        // Pins that computer's island in place, or lets it be dragged again.
        void LockIsland(const std::string& fingerprint, bool locked);

        // peer-open, peer-pair, peer-forget, peer-block, peer-terminal, peer-update, save-to-public, run-on-N,
        // worker-stop, worker-log, worker-update.
        void Register(ActionRegistry& actions);
        // Lets paired computers run commands here (or stops them), and remembers it in gibson.conf.
        void ToggleRemoteCommands();

        // Files from this computer to a door or a remote room (file:// uris).
        void SendTo(const std::string& uri, const std::vector<std::string>& items) { m_remote.SendTo(uri, items); }
        // Images and videos (file:// uris) opened fullscreen on that computer's screen.
        void ShowFiles(const std::string& fingerprint, const std::vector<std::string>& items);
        // This computer has a picture or a video playing on that screen.
        bool Showing(const std::string& fingerprint) const { return m_showing.count(fingerprint) != 0; }
        // Double-click on the screen: the player on this computer, for what it is showing.
        void OpenPlayer(const std::string& uri, double x, double y);
        // show-open: a file dialog, then those files on that screen.
        void PickShow(const std::string& uri);
        // show-stop: ends the showing this computer started on that screen. The menu calls it Close.
        void StopShow(const std::string& uri);
        // show-pause, show-next, show-previous, show-forward, show-back, show-subtitles.
        void ControlShow(const std::string& uri, const std::string& command);

        // Commands on other computers: where one can run now, and running it there.
        std::vector<RemoteRuns::Target> RunTargets() const { return m_runs.Targets(); }
        void RunOn(const std::string& fingerprint, const std::string& objectId) { m_runs.RunCommand(fingerprint, objectId); }
        // A command another computer shares (gibson-run:// uris): run it there, or read its line.
        bool RunShared(const std::string& uri) { return m_runs.RunSharedUri(uri); }
        std::string SharedCommandText(const std::string& uri) const { return m_runs.SharedCommandText(uri); }

        // Remote rooms: a file opens from the cache; or is kept in our share.
        void OpenRemote(const std::string& uri) { m_remote.OpenRemote(uri); }
        void SaveToPublic(const std::string& uri) { m_remote.SaveToPublic(uri); }
        std::string PeerName(const std::string& fingerprint) const { return m_directory.NameOf(fingerprint); }
        // Null when there is no such computer.
        const PeerView* FindPeer(const std::string& fingerprint) const { return m_directory.Find(fingerprint); }
        bool IsSelf(const std::string& fingerprint) const { return m_host.IsSelf(fingerprint); }
        std::string OwnShareUri() const { return m_host.OwnShareUri(); }
        const std::vector<PeerView>& Peers() const { return m_directory.All(); }

        // The model on our CPU prism, for paired computers to show (empty: plain).
        void SetLocalPrism(const std::string& key) { m_prisms.SetLocal(key); }
        // How a model a paired computer sets on our prism is worn here.
        void SetPrismApplier(std::function<bool(const std::string& key)> apply) { m_prisms.SetApplier(std::move(apply)); }

    private:
        void OnPeers(std::vector<PeerView> peers);
        void PublishWeb();
        // Hands the service the commands marked as shared.
        void PushSharedCommands();
        // Paints a still of the drop on that computer's screen.
        void OfferPreview(const std::string& fingerprint, const std::vector<std::string>& paths);
        void GrabPreviewFrame(const std::string& fingerprint, const std::string& media, int epoch);
        void FinishPreview(const std::string& fingerprint, int epoch, const std::string& jpeg);
        void ClearPreview(const std::string& fingerprint);
        // The files this computer last sent to that screen, for the player here.
        void RememberClip(const std::string& fingerprint, const std::vector<std::string>& paths);
        void ForgetClip(const std::string& fingerprint);

        // A frame grab that finishes after this object is gone does not touch it.
        struct PreviewGate
        {
            bool open{true};
        };
        std::shared_ptr<PreviewGate> m_previewGate = std::make_shared<PreviewGate>();
        std::map<std::string, int> m_previewEpoch;
        // Bumps when a show is sent or stopped, so a late reply cannot revive a closed one.
        std::map<std::string, int> m_showEpoch;
        std::set<std::string> m_showing;
        // Images and videos last sent to that screen, by fingerprint.
        std::map<std::string, std::vector<std::string>> m_clips;

        AppContext& m_app;
        // In this order: each uses the ones above it, and they go in reverse.
        ShareHost m_host;
        PeerDirectory m_directory;
        ShareNotifier m_notifier;
        DoorActions m_doors;
        RemoteFiles m_remote;
        RemoteRuns m_runs;
        UpdateActions m_updates;
        WorkerActions m_workers;
        PrismModels m_prisms;
        HostActions m_hostActions;
        // What this computer tells the ones watching it.
        SelfStatsFeed m_stats;
        PeerStats m_selfStats;
    };
}
