#pragma once

// How the browser terminals are reached, as the desktop keeps it in
// $XDG_RUNTIME_DIR/gibson/web-terminals.txt (0600, in a folder only this user opens)
// while they are on, for `gibson-desktop --web-qr` and the top bar's QR code:
//
//   https://192.168.50.250:47616
//   PIN 1160-1917
//   Certificate SHA-256 3B:29:...
//   Sign-in https://192.168.50.250:47616/#<key>
//
// The sign-in link is what the QR code holds: it logs in without the PIN.

#include "Qr.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct WebSignIn
    {
        // The addresses, as the desktop shows them (the first one first).
        std::string where;
        std::string pin;
        std::string fingerprint;
        std::string link;

        bool operator==(const WebSignIn&) const = default;
    };

    std::string WebSignInText(const WebSignIn& signIn);
    // Nullopt when it holds no address, or no sign-in link (written by an older Gibson).
    std::optional<WebSignIn> ParseWebSignIn(std::string_view text);
    std::string WebSignInPath();

    // `link` (https://host:port...) with `host` (an IPv4 or IPv6 address) in place of its own:
    // the same page and key over another network, such as Tailscale. Nullopt for a link with no host.
    std::optional<std::string> WithWebHost(std::string_view link, std::string_view host);

    // The code as lines of text for a terminal with light text on a dark background: two rows a
    // line (half blocks), the light modules drawn, with the quiet zone of 4 around it.
    std::vector<std::string> QrTextLines(const QrMatrix& qr);
}
