#include "LlmModels.h"

#include "Json.h"
#include "LlmRouter.h"

#include <map>
#include <set>

namespace Gibson
{
    std::string LlmModelListJson(const std::vector<PeerView>& peers)
    {
        std::map<std::string, std::set<std::string>> owners;
        for (const PeerView& peer : peers)
        {
            if (!LlmReachable(peer))
            {
                continue;
            }
            for (const std::string& id : peer.llmModels)
            {
                owners[id].insert(peer.name);
            }
        }
        std::string out = "{\"object\":\"list\",\"data\":[";
        bool first = true;
        for (const auto& [id, names] : owners)
        {
            std::string joined;
            for (const std::string& name : names)
            {
                joined += (joined.empty() ? "" : ", ") + name;
            }
            out += (first ? "" : ",") + std::string("{\"id\":") + JsonQuote(id) + ",\"object\":\"model\",\"created\":0,\"owned_by\":" + JsonQuote(joined) + "}";
            first = false;
        }
        out += "]}";
        return out;
    }
}
