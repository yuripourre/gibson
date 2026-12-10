#pragma once

// Reading what a client sent to the endpoint, and writing its errors.

#include "Http.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    // The "model" of a JSON request body; nullopt when there is none or it is not a string.
    std::optional<std::string> ModelOf(std::string_view body);

    // Whether the request is from a program on this computer rather than a web page: Host is this
    // endpoint's own address (so a rebound DNS name fails) and there is no Origin.
    bool FromLocalClient(const HttpRequest& request, uint16_t port);

    // A complete response with OpenAI's error body: {"error":{"message","type","code"}}.
    std::string LlmErrorResponse(int status, std::string_view message, std::string_view type, std::string_view code,
        const std::map<std::string, std::string>& extra = {});
}
