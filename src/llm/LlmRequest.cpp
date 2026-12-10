#include "LlmRequest.h"

#include "Json.h"

namespace Gibson
{
    std::optional<std::string> ModelOf(std::string_view body)
    {
        const std::optional<JsonValue> json = JsonValue::Parse(body);
        if (!json || !json->IsObject() || !(*json)["model"].IsString() || (*json)["model"].AsString().empty())
        {
            return std::nullopt;
        }
        return (*json)["model"].AsString();
    }

    bool FromLocalClient(const HttpRequest& request, uint16_t port)
    {
        if (request.headers.count("origin") > 0)
        {
            return false;
        }
        const auto host = request.headers.find("host");
        if (host == request.headers.end())
        {
            return false;
        }
        const std::string suffix = ":" + std::to_string(port);
        for (const char* name : {"127.0.0.1", "localhost", "[::1]"})
        {
            if (host->second == name + suffix)
            {
                return true;
            }
        }
        return false;
    }

    std::string LlmErrorResponse(int status, std::string_view message, std::string_view type, std::string_view code,
        const std::map<std::string, std::string>& extra)
    {
        const std::string body = "{\"error\":{\"message\":" + JsonQuote(message) + ",\"type\":" + JsonQuote(type) + ",\"code\":" + JsonQuote(code) + "}}";
        return HttpResponse(status, "application/json", body, extra);
    }
}
