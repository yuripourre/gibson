#pragma once

// Non-destructive signs that a device on the local network is exposed, for the
// network audit. Each probe only looks: it connects, reads what the service
// offers, and never logs in, sends a password or an auth key, or an exploit.
// It can show that a door is open, not walk through it.

#include <cstdint>
#include <optional>
#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // One thing found open on a device, in words for the report.
    struct Exposure
    {
        // "adb-no-auth", "telnet", "web-no-login": which check raised it.
        std::string id;
        uint16_t port{};
        // What it means, plainly: "ADB accepts connections and asks for no authorization".
        std::string detail;
    };

    // ADB on 5555: nullopt when nothing is there; "open" when it answers but
    // demands authorization (safer); "no-auth" when it connects with none (red).
    // Sends only the CNXN banner adb always sends, never an auth key.
    std::optional<std::string> AdbState(uint32_t address, int timeoutMs);

    // A plaintext login service (telnet, and the like): true when `port` answers
    // with a banner or a login prompt, i.e. a remote shell is listening in the clear.
    bool TelnetOpen(uint32_t address, uint16_t port, int timeoutMs);

    // A web service that serves its page with no login: true when a plain GET /
    // returns 200 with a body, false when it asks to log in (401, or a redirect
    // to a login page) or does not answer.
    bool WebWithoutLogin(uint32_t address, uint16_t port, int timeoutMs);

    // Reads the ADB handshake reply: "no-auth" (a CNXN came back), "open" (it
    // asked to authorize), or empty (neither). Pulled out so it is unit-tested.
    std::string AdbReplyState(const std::string& reply);
    // Whether an HTTP response (headers, then body) is an unprotected page.
    bool HttpUnprotected(const std::string& response);

    // A service's greeting on `port` (telnet, FTP, UPnP...), up to a few bytes;
    // nullopt when it does not connect. The read Gibson's data-driven checks use
    // for `"from": "banner"`.
    std::optional<std::string> ReadBanner(uint32_t address, uint16_t port, int timeoutMs);
    // A plain GET of `path` on `port`, the whole response (headers and body);
    // nullopt when it does not connect. For `"from": "http"`. Sends only a GET.
    std::optional<std::string> HttpGet(uint32_t address, uint16_t port, const std::string& path, int timeoutMs);

    // Every exposure of the device at `address`, given its `open` ports (from
    // OpenTcpPorts). `stop` ends it early. Only the ports present are probed.
    std::vector<Exposure> CheckExposure(uint32_t address, const std::vector<uint16_t>& open, int timeoutMs, const std::function<bool()>& stop);
}
