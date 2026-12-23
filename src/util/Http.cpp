#include "Http.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        std::string Lower(std::string text)
        {
            for (char& c : text)
            {
                c = static_cast<char>(g_ascii_tolower(c));
            }
            return text;
        }

        std::string_view Trim(std::string_view text)
        {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
            {
                text.remove_suffix(1);
            }
            return text;
        }

        std::string Decode(std::string_view text)
        {
            std::string plus{text};
            for (char& c : plus)
            {
                if (c == '+')
                {
                    c = ' ';
                }
            }
            g_autofree char* decoded = g_uri_unescape_string(plus.c_str(), nullptr);
            return decoded ? decoded : "";
        }

        const char* Reason(int status)
        {
            switch (status)
            {
            case 200: return "OK";
            case 204: return "No Content";
            case 301: return "Moved Permanently";
            case 304: return "Not Modified";
            case 400: return "Bad Request";
            case 401: return "Unauthorized";
            case 403: return "Forbidden";
            case 404: return "Not Found";
            case 411: return "Length Required";
            case 413: return "Payload Too Large";
            case 503: return "Service Unavailable";
            case 429: return "Too Many Requests";
            default: return "Error";
            }
        }
    }

    size_t HeaderEnd(std::string_view data)
    {
        const size_t end = data.find("\r\n\r\n");
        return end == std::string_view::npos ? end : end + 4;
    }

    std::optional<HttpRequest> ParseHttpRequest(std::string_view head)
    {
        if (head.size() > MaxHeaderBytes)
        {
            return std::nullopt;
        }
        HttpRequest request;
        size_t lineEnd = head.find("\r\n");
        if (lineEnd == std::string_view::npos)
        {
            return std::nullopt;
        }
        const std::string_view line = head.substr(0, lineEnd);
        const size_t firstSpace = line.find(' ');
        const size_t secondSpace = firstSpace == std::string_view::npos ? firstSpace : line.find(' ', firstSpace + 1);
        if (secondSpace == std::string_view::npos)
        {
            return std::nullopt;
        }
        request.method = std::string(line.substr(0, firstSpace));
        const std::string_view target = line.substr(firstSpace + 1, secondSpace - firstSpace - 1);
        const std::string_view version = line.substr(secondSpace + 1);
        if ((request.method != "GET" && request.method != "POST") || target.empty() || target[0] != '/' ||
            (version != "HTTP/1.1" && version != "HTTP/1.0"))
        {
            return std::nullopt;
        }
        const size_t question = target.find('?');
        request.path = Decode(target.substr(0, question));
        if (request.path.find("..") != std::string::npos)
        {
            return std::nullopt;
        }
        if (question != std::string_view::npos)
        {
            std::string_view rest = target.substr(question + 1);
            while (!rest.empty())
            {
                const size_t amp = rest.find('&');
                const std::string_view pair = rest.substr(0, amp);
                const size_t eq = pair.find('=');
                request.query[Decode(pair.substr(0, eq))] = eq == std::string_view::npos ? "" : Decode(pair.substr(eq + 1));
                rest = amp == std::string_view::npos ? std::string_view{} : rest.substr(amp + 1);
            }
        }
        size_t pos = lineEnd + 2;
        while (pos < head.size())
        {
            lineEnd = head.find("\r\n", pos);
            if (lineEnd == std::string_view::npos)
            {
                return std::nullopt;
            }
            const std::string_view header = head.substr(pos, lineEnd - pos);
            pos = lineEnd + 2;
            if (header.empty())
            {
                break;
            }
            const size_t colon = header.find(':');
            if (colon == std::string_view::npos || colon == 0)
            {
                return std::nullopt;
            }
            request.headers[Lower(std::string(header.substr(0, colon)))] = std::string(Trim(header.substr(colon + 1)));
        }
        return request;
    }

    std::string HttpResponseHead(int status, std::string_view contentType, uint64_t length,
        const std::map<std::string, std::string>& extra)
    {
        std::string out = "HTTP/1.1 " + std::to_string(status) + " " + Reason(status) + "\r\n";
        out += "Content-Type: " + std::string(contentType) + "\r\n";
        out += "Content-Length: " + std::to_string(length) + "\r\n";
        out += "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n";
        // No other site may frame the terminal (to trick clicks into it), and
        // nothing the page links to learns its address.
        out += "X-Frame-Options: DENY\r\nContent-Security-Policy: frame-ancestors 'none'\r\nReferrer-Policy: no-referrer\r\n";
        for (const auto& [name, value] : extra)
        {
            out += name + ": " + value + "\r\n";
        }
        out += "\r\n";
        return out;
    }

    std::string HttpResponse(int status, std::string_view contentType, std::string_view body,
        const std::map<std::string, std::string>& extra)
    {
        std::string out = HttpResponseHead(status, contentType, body.size(), extra);
        out.append(body);
        return out;
    }

    std::string CookieValue(std::string_view header, std::string_view name)
    {
        while (!header.empty())
        {
            const size_t semi = header.find(';');
            const std::string_view part = Trim(header.substr(0, semi));
            const size_t eq = part.find('=');
            if (eq != std::string_view::npos && part.substr(0, eq) == name)
            {
                return std::string(part.substr(eq + 1));
            }
            header = semi == std::string_view::npos ? std::string_view{} : header.substr(semi + 1);
        }
        return {};
    }
}

namespace Gibson
{
    std::optional<size_t> ContentLength(const HttpRequest& request)
    {
        const auto it = request.headers.find("content-length");
        if (it == request.headers.end() || it->second.empty() || it->second.size() > 15)
        {
            return std::nullopt;
        }
        size_t value = 0;
        for (const char c : it->second)
        {
            if (c < '0' || c > '9')
            {
                return std::nullopt;
            }
            value = value * 10 + static_cast<size_t>(c - '0');
        }
        return value;
    }

    bool ExpectsContinue(const HttpRequest& request)
    {
        const auto it = request.headers.find("expect");
        return it != request.headers.end() && Lower(it->second) == "100-continue";
    }
}
