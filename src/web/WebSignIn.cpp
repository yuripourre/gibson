#include "WebSignIn.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        constexpr std::string_view PinPrefix = "PIN ";
        constexpr std::string_view FingerprintPrefix = "Certificate SHA-256 ";
        constexpr std::string_view LinkPrefix = "Sign-in ";
        constexpr int QuietModules = 4;

        bool StartsWith(std::string_view line, std::string_view prefix) { return line.substr(0, prefix.size()) == prefix; }
    }

    std::string WebSignInText(const WebSignIn& signIn)
    {
        return signIn.where + "\n" + std::string(PinPrefix) + signIn.pin + "\n" + std::string(FingerprintPrefix) + signIn.fingerprint + "\n" +
               std::string(LinkPrefix) + signIn.link + "\n";
    }

    std::optional<WebSignIn> ParseWebSignIn(std::string_view text)
    {
        WebSignIn signIn;
        size_t start = 0;
        bool first = true;
        while (start < text.size())
        {
            const size_t end = std::min(text.find('\n', start), text.size());
            const std::string_view line = text.substr(start, end - start);
            start = end + 1;
            if (first)
            {
                signIn.where = std::string(line);
                first = false;
            }
            else if (StartsWith(line, PinPrefix))
            {
                signIn.pin = std::string(line.substr(PinPrefix.size()));
            }
            else if (StartsWith(line, FingerprintPrefix))
            {
                signIn.fingerprint = std::string(line.substr(FingerprintPrefix.size()));
            }
            else if (StartsWith(line, LinkPrefix))
            {
                signIn.link = std::string(line.substr(LinkPrefix.size()));
            }
        }
        if (!StartsWith(signIn.where, "http") || !StartsWith(signIn.link, "http"))
        {
            return std::nullopt;
        }
        return signIn;
    }

    std::string WebSignInPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_runtime_dir(), "gibson", "web-terminals.txt", nullptr);
        return path;
    }

    std::optional<std::string> WithWebHost(std::string_view link, std::string_view host)
    {
        constexpr std::string_view Scheme = "https://";
        if (!StartsWith(link, Scheme) || host.empty())
        {
            return std::nullopt;
        }
        const std::string_view rest = link.substr(Scheme.size());
        const size_t pathStart = std::min(rest.find_first_of("/#"), rest.size());
        const std::string_view authority = rest.substr(0, pathStart);
        // The port's colon: after the bracket of an IPv6 address, or the only one.
        const size_t bracket = authority.rfind(']');
        const size_t colon = authority.find(':', bracket == std::string_view::npos ? 0 : bracket);
        if (authority.empty())
        {
            return std::nullopt;
        }
        std::string out(Scheme);
        const bool six = host.find(':') != std::string_view::npos;
        out += six ? "[" + std::string(host) + "]" : std::string(host);
        if (colon != std::string_view::npos)
        {
            out += authority.substr(colon);
        }
        out += rest.substr(pathStart);
        return out;
    }

    std::vector<std::string> QrTextLines(const QrMatrix& qr)
    {
        std::vector<std::string> lines;
        if (qr.size == 0)
        {
            return lines;
        }
        // Outside the code is quiet (light), as the standard asks.
        const auto light = [&](int x, int y) { return !qr.At(x, y); };
        for (int y = -QuietModules; y < qr.size + QuietModules; y += 2)
        {
            std::string line;
            for (int x = -QuietModules; x < qr.size + QuietModules; ++x)
            {
                const bool top = light(x, y);
                const bool bottom = y + 1 < qr.size + QuietModules && light(x, y + 1);
                line += top && bottom ? "\u2588" : top ? "\u2580" : bottom ? "\u2584" : " ";
            }
            lines.push_back(line);
        }
        return lines;
    }
}
