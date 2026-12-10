#pragma once

// The endpoint for a running ShareService: the one place that joins the two.

#include "LlmApiServer.h"

#include <cstdint>
#include <memory>

namespace Gibson
{
    class ShareService;

    // Starts the endpoint on 127.0.0.1:`port`, sending requests through `service`. Null (and a line on
    // stderr) when the port is taken. Destroy it before the service: its requests hold the service's channels.
    std::unique_ptr<LlmApiServer> StartLlmEndpoint(ShareService& service, uint16_t port);
}
