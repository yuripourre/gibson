#include "LlmEndpoint.h"

#include "ShareService.h"

namespace Gibson
{
    std::unique_ptr<LlmApiServer> StartLlmEndpoint(ShareService& service, uint16_t port)
    {
        LlmApiSources sources;
        sources.peers = [&service] { return service.PeersFromAnyThread(); };
        sources.open = [&service](const PeerView& node, const std::string& method, const std::string& path, const std::string& body, std::string& error) {
            return service.OpenLlm(node, method, path, body, error);
        };
        auto server = std::make_unique<LlmApiServer>(std::move(sources), port);
        if (!server->Start())
        {
            return nullptr;
        }
        return server;
    }
}
