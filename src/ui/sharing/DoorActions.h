#pragma once

#include "AppContext.h"
#include "PeerDirectory.h"
#include "ShareHost.h"
#include "ShareNotifier.h"
#include "actions/ActionRegistry.h"

#include <functional>
#include <string>

namespace Gibson
{
    // What can be done to a door (another computer): open it, pair with it,
    // forget it, never allow it.
    class DoorActions
    {
    public:
        DoorActions(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier);

        // A door was double-clicked (pairing first when needed).
        void OpenDoor(const std::string& uri);
        void PairDoor(const std::string& uri);
        void ForgetDoor(const std::string& uri);
        // Toggles whether the island can be dragged (peer-lock).
        void LockDoor(const std::string& uri);
        void BlockDoor(const std::string& uri);
        // Opens the browser terminals page of a paired computer in the default browser.
        void OpenWeb(const std::string& uri);

        // peer-open, peer-pair, peer-forget, peer-block.
        void Register(ActionRegistry& actions);

    private:
        void Pair(const std::string& fingerprint, std::function<void()> paired);

        AppContext& m_app;
        ShareHost& m_host;
        const PeerDirectory& m_peers;
        ShareNotifier& m_notifier;
    };
}
