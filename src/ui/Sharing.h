#pragma once

#include "AppContext.h"
#include "ShareService.h"
#include "ShellBridge.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    // The computers around: owns the ShareService and everything that shows
    // it or asks about it (doors, pairing, notifications, remote rooms).
    // Does nothing when sharing is off in the config, or when another Gibson
    // of the same user already shares.
    class Sharing
    {
    public:
        explicit Sharing(AppContext& app);
        ~Sharing();
        Sharing(const Sharing&) = delete;
        Sharing& operator=(const Sharing&) = delete;

        void Start();
        bool Active() const { return m_service != nullptr; }
        ShareService* Service() { return m_service.get(); }

        // This computer's numbers, from the system monitor.
        void OnSnapshot(const SystemSnapshot& snapshot);
        // The window shows (or not): paired computers push their stats only then.
        void SetWatching(bool watching);
        // Another computer is watching ours, so the monitor must keep running.
        bool Watched() const { return m_service && m_service->BeingWatched(); }

        // A door was double-clicked (pairing first when needed).
        void OpenDoor(const std::string& uri);
        void PairDoor(const std::string& uri);
        void ForgetDoor(const std::string& uri);
        void BlockDoor(const std::string& uri);

        // Files from this computer to a door or a remote room (file:// uris).
        void SendTo(const std::string& uri, const std::vector<std::string>& items);

        // Remote rooms: a file opens from the cache; or is kept in our share.
        void OpenRemote(const std::string& uri);
        void SaveToPublic(const std::string& uri);
        std::string PeerName(const std::string& fingerprint) const;
        bool IsSelf(const std::string& fingerprint) const;
        std::string OwnShareUri() const;
        const std::vector<PeerView>& Peers() const { return m_peers; }

    private:
        void OnPeers(std::vector<PeerView> peers);
        void AskToPair(const PairPrompt& prompt, std::function<void(bool)> answer);
        void OnReceived(const std::string& sender, int count, const std::string& folder);
        bool ListRemote(const std::string& uri, bool showHidden, int maxItems, DirectoryLister::Listed done);
        // A shell notification, or a dialog when the shell cannot show one.
        void Note(const std::string& title, const std::string& body, std::vector<std::pair<std::string, std::string>> actions,
            std::function<void(const std::string& action)> chosen);
        void Pair(const std::string& fingerprint, std::function<void()> paired);

        AppContext& m_app;
        std::unique_ptr<ShareService> m_service;
        int m_lock{-1};
        std::vector<PeerView> m_peers;
        // What was last handed to the service.
        PeerStats m_sent;
        NotificationWatch m_notifications;
        std::map<uint32_t, std::function<void(const std::string&)>> m_handlers;
        // The first thing that went wrong in each computer's line of sends.
        std::map<std::string, std::string> m_sendErrors;
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
    };

    // A modal-free message with buttons (the first is the default for closing);
    // `chosen` gets the button's index, or -1 when dismissed. `cancel` closes it.
    void ShowAlert(GtkWindow* parent, const std::string& title, const std::string& detail, const std::vector<std::string>& buttons,
        GCancellable* cancel, std::function<void(int)> chosen);
}
