#include "LlmRouter.h"

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (char& c : out)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }

        bool Pinned(const PeerView& peer, std::string_view pin)
        {
            if (pin.empty())
            {
                return true;
            }
            return Lower(peer.name) == Lower(pin) || (peer.fingerprint.size() >= pin.size() && peer.fingerprint.compare(0, pin.size(), pin) == 0);
        }
    }

    bool LlmModelMatches(std::string_view advertised, std::string_view requested)
    {
        constexpr std::string_view Latest = ":latest";
        if (advertised == requested)
        {
            return true;
        }
        auto bare = [&](std::string_view id) {
            return id.size() > Latest.size() && id.substr(id.size() - Latest.size()) == Latest ? id.substr(0, id.size() - Latest.size()) : id;
        };
        return !requested.empty() && bare(advertised) == bare(requested);
    }

    bool LlmReachable(const PeerView& peer)
    {
        return peer.self || (peer.paired && peer.state == PeerState::Online);
    }

    std::vector<PeerView> LlmNodesFor(const std::vector<PeerView>& peers, std::string_view model, std::string_view pin)
    {
        std::vector<PeerView> nodes;
        for (const PeerView& peer : peers)
        {
            if (LlmReachable(peer) && Pinned(peer, pin) &&
                std::any_of(peer.llmModels.begin(), peer.llmModels.end(), [&](const std::string& id) { return LlmModelMatches(id, model); }))
            {
                nodes.push_back(peer);
            }
        }
        std::stable_sort(nodes.begin(), nodes.end(), [](const PeerView& a, const PeerView& b) { return a.self && !b.self; });
        return nodes;
    }

    std::vector<PeerView> LlmCandidates(const std::vector<PeerView>& peers, std::string_view model, std::string_view pin,
        const std::map<std::string, int>& inFlight, int perNodeCap, const std::set<std::string>& tried, unsigned rotation)
    {
        std::vector<PeerView> usable;
        for (PeerView& node : LlmNodesFor(peers, model, pin))
        {
            const auto busy = inFlight.find(node.fingerprint);
            if (tried.count(node.fingerprint) == 0 && (busy == inFlight.end() || busy->second < perNodeCap))
            {
                usable.push_back(std::move(node));
            }
        }
        if (usable.empty())
        {
            return usable;
        }
        std::rotate(usable.begin(), usable.begin() + rotation % usable.size(), usable.end());
        auto load = [&](const PeerView& node) {
            const auto busy = inFlight.find(node.fingerprint);
            return busy == inFlight.end() ? 0 : busy->second;
        };
        std::stable_sort(usable.begin(), usable.end(), [&](const PeerView& a, const PeerView& b) {
            if (load(a) != load(b))
            {
                return load(a) < load(b);
            }
            return a.self && !b.self;
        });
        return usable;
    }
}
