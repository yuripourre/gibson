#pragma once

#include "AppContext.h"
#include "PeerDirectory.h"
#include "ShareHost.h"
#include "ShareNotifier.h"
#include "actions/ActionRegistry.h"

#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // Files between computers: listing another computer's rooms, opening and
    // keeping its files, and sending ours.
    class RemoteFiles
    {
    public:
        RemoteFiles(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier);

        // The lister's way into gibson:// rooms; false when `uri` is not one.
        bool ListRemote(const std::string& uri, bool showHidden, int maxItems, DirectoryLister::Listed done);
        // A file opens from the cache.
        void OpenRemote(const std::string& uri);
        // A file is kept in our share.
        void SaveToPublic(const std::string& uri);
        // Files from this computer to a door or a remote room (file:// uris).
        void SendTo(const std::string& uri, const std::vector<std::string>& items);

        // save-to-public.
        void Register(ActionRegistry& actions);

    private:
        AppContext& m_app;
        ShareHost& m_host;
        const PeerDirectory& m_peers;
        ShareNotifier& m_notifier;
        // The first thing that went wrong in each computer's line of sends.
        std::map<std::string, std::string> m_sendErrors;
    };
}
