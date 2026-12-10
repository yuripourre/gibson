#pragma once

// GET /v1/models: every model the reachable computers serve, in OpenAI's list shape.

#include "Peer.h"

#include <string>
#include <vector>

namespace Gibson
{
    // {"object":"list","data":[{"id","object":"model","created":0,"owned_by":"<computers>"}]},
    // each id once, sorted; owned_by names the computers that serve it.
    std::string LlmModelListJson(const std::vector<PeerView>& peers);
}
