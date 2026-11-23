#pragma once

#include "AppContext.h"
#include "HostSetup.h"
#include "PeerDirectory.h"
#include "ShareHost.h"
#include "ShareNotifier.h"
#include "actions/ActionRegistry.h"

#include <gio/gio.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    // Computers added by address, such as a rented server (hosts= in gibson.conf):
    //
    //   add-computer       asks for its SSH address (and, when this computer's key is not
    //                      there yet, the password: used once to put it there, on the
    //                      account and on root through sudo, then forgotten), then in the background sets
    //                      Gibson up there (scripts/vps-install.sh) when asked to,
    //                      adds it to hosts=, waits for its door and pairs with it.
    //                      The code is checked over SSH, which is already trusted:
    //                      `gibson-headless accept <code>` there takes only the code
    //                      computed here, so nobody has to compare codes by eye.
    //   peer-remove-host   takes it out of hosts= and forgets it.
    //
    // One notification follows each computer's setup, updated in place.
    class HostActions
    {
    public:
        HostActions(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier);
        ~HostActions();
        HostActions(const HostActions&) = delete;
        HostActions& operator=(const HostActions&) = delete;

        void Register(ActionRegistry& actions);

    private:
        struct Setup;

        void Ask();
        void Begin(const SshTarget& target, const std::string& password, const std::string& account, bool install);
        // The host's SSH key, before anything is sent to it: known already, or shown
        // to the user and kept in known_hosts only once they say it is that computer.
        void CheckHostKey(Setup& setup);
        void TrustHostKey(const std::string& key, const std::vector<HostKey>& keys);
        // Logging in with this computer's key, putting it there with the password first when it is not.
        void GetAccess(Setup& setup);
        void UseKey(const std::string& key);
        void TryPassword(const std::string& key, const std::string& publicKey, size_t account);
        // On to the installer, or to asking who it is.
        void Proceed(Setup& setup);
        void RunInstaller(Setup& setup);
        void OnInstallLine(const std::string& key, const std::string& line);
        void OnInstallerExit(const std::string& key, bool ok);
        void AskWhoItIs(Setup& setup);
        void WaitForDoor(Setup& setup);
        void PairWith(Setup& setup);
        void Accept(const std::string& key, const std::string& code, int attempt);
        void Finish(const std::string& key, const std::string& title, const std::string& body);
        void Say(Setup& setup, const std::string& title, const std::string& body);
        void Remove(const std::string& uri);
        Setup* Find(const std::string& key);

        AppContext& m_app;
        ShareHost& m_host;
        const PeerDirectory& m_peers;
        ShareNotifier& m_notifier;
        // By host: one setup at a time for each.
        std::map<std::string, std::unique_ptr<Setup>> m_setups;
        // Expires with this object, for the callbacks of programs still running.
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
    };
}
