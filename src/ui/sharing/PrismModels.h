#pragma once

#include "AppContext.h"
#include "Peer.h"
#include "actions/ActionRegistry.h"
#include "sharing/PeerDirectory.h"
#include "sharing/ShareHost.h"
#include "sharing/ShareNotifier.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // The models on the CPU prisms of the computers around:
    //   - tells paired computers which one ours wears (PRISMMODEL) and hands
    //     them its mesh (PRISMMESH);
    //   - fetches each paired computer's, once per key, into the model store,
    //     and draws it on its island;
    //   - sets one on another computer that allows remote commands (SETPRISM),
    //     and takes one another computer sets here.
    class PrismModels
    {
    public:
        PrismModels(AppContext& app, ShareHost& host, ShareNotifier& notifier);

        // Once the service runs: where our mesh is read from, and our key.
        void Start();
        // Our prism's key (empty: plain), told to paired computers.
        void SetLocal(const std::string& key);
        // How to wear a key here (CpuModelActions::Apply); false when it cannot.
        void SetApplier(std::function<bool(const std::string& key)> apply) { m_apply = std::move(apply); }
        // The computers around changed: fetch what is new, draw what is here.
        void OnPeers(const std::vector<PeerView>& peers);
        // A paired computer set our prism (ShareCallbacks::prismSet).
        void OnSet(const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh);

        // peer-cpu-model-set, peer-cpu-model-clear (on a door's gibson:// uri).
        void Register(ActionRegistry& actions);

    private:
        void Fetch(const std::string& fingerprint, const std::string& key);
        void SetOn(const std::string& fingerprint, const std::string& key);
        void Draw();

        AppContext& m_app;
        ShareHost& m_host;
        ShareNotifier& m_notifier;
        std::function<bool(const std::string& key)> m_apply;
        std::string m_local;
        // Each paired computer's key, as last told.
        std::map<std::string, std::string> m_keys;
        // Being fetched, and those that could not be (asked again only once the key changes).
        std::set<std::string> m_fetching;
        std::set<std::string> m_failed;
    };
}
