#pragma once

// The little HTTP the terminal page needs: one request read, one response written.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    constexpr size_t MaxHeaderBytes = 8192;

    struct HttpRequest
    {
        std::string method;
        std::string path;                           // without the query
        std::map<std::string, std::string> query;   // decoded
        std::map<std::string, std::string> headers; // names in lower case
    };

    // Where the header block of `data` ends (the byte after the blank line), or
    // npos while it is incomplete.
    size_t HeaderEnd(std::string_view data);

    // Parses a request head (through the blank line). Nullopt for anything
    // malformed, or not HTTP/1.x GET/POST.
    std::optional<HttpRequest> ParseHttpRequest(std::string_view head);

    // A complete response with Content-Length and no keep-alive.
    // The same headers for a body of `length` bytes that the caller sends after them.
    std::string HttpResponseHead(int status, std::string_view contentType, uint64_t length,
        const std::map<std::string, std::string>& extra = {});
    std::string HttpResponse(int status, std::string_view contentType, std::string_view body,
        const std::map<std::string, std::string>& extra = {});

    // The Content-Length header as a whole number; nullopt when absent or not one.
    std::optional<size_t> ContentLength(const HttpRequest& request);

    // Whether the client sent `Expect: 100-continue` and waits for the go-ahead.
    bool ExpectsContinue(const HttpRequest& request);

    // The value of `name` in a Cookie header, or empty.
    std::string CookieValue(std::string_view header, std::string_view name);
}
