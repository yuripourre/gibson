#include "ExposureCheck.h"

#include "Net.h"

#include <gio/gio.h>

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        constexpr uint16_t AdbPort = 5555;

        // The message adb sends to open a connection: A_CNXN, version, max data,
        // then the system identity "host::". Reading the reply tells auth from none;
        // no auth key (A_AUTH with a signature) is ever sent, so nothing is unlocked.
        std::string AdbConnectBanner()
        {
            auto put32 = [](std::string& out, uint32_t value) {
                for (int i = 0; i < 4; ++i)
                {
                    out.push_back(static_cast<char>((value >> (i * 8)) & 0xff));
                }
            };
            const std::string payload = "host::\0";
            const std::string body("host::", 6);
            uint32_t check = 0;
            for (const unsigned char c : body)
            {
                check += c;
            }
            std::string banner;
            put32(banner, 0x4e584e43);              // A_CNXN
            put32(banner, 0x01000000);              // version
            put32(banner, 256 * 1024);              // max payload
            put32(banner, static_cast<uint32_t>(body.size() + 1));
            put32(banner, check);
            put32(banner, 0x4e584e43 ^ 0xffffffff); // magic = command ^ 0xffffffff
            banner += body;
            banner.push_back('\0');
            (void)payload;
            return banner;
        }

        // Connects, optionally writes `send`, reads up to `want` bytes within the
        // timeout; empty when it could not connect.
        std::string Exchange(uint32_t address, uint16_t port, const std::string& send, size_t want, int timeoutMs)
        {
            g_autoptr(GSocketClient) client = g_socket_client_new();
            const guint seconds = static_cast<guint>(std::max(1, timeoutMs / 1000));
            g_socket_client_set_timeout(client, seconds);
            const std::string host = FormatIpv4(address);
            g_autoptr(GSocketConnectable) target = g_network_address_new(host.c_str(), port);
            g_autoptr(GSocketConnection) connection = g_socket_client_connect(client, target, nullptr, nullptr);
            if (connection == nullptr)
            {
                return {};
            }
            g_socket_set_timeout(g_socket_connection_get_socket(connection), seconds);
            if (!send.empty())
            {
                GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
                if (!g_output_stream_write_all(out, send.data(), send.size(), nullptr, nullptr, nullptr))
                {
                    return {};
                }
            }
            GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
            std::string got;
            char buffer[1024];
            while (got.size() < want)
            {
                const gssize read = g_input_stream_read(in, buffer, std::min(sizeof buffer, want - got.size()), nullptr, nullptr);
                if (read <= 0)
                {
                    break;
                }
                got.append(buffer, static_cast<size_t>(read));
            }
            return got;
        }
    }

    std::optional<std::string> ReadBanner(uint32_t address, uint16_t port, int timeoutMs)
    {
        const std::string reply = Exchange(address, port, {}, 64, timeoutMs);
        return reply.empty() ? std::nullopt : std::optional<std::string>{reply};
    }

    std::optional<std::string> HttpGet(uint32_t address, uint16_t port, const std::string& path, int timeoutMs)
    {
        const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + FormatIpv4(address) + "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        const std::string reply = Exchange(address, port, request, 4096, timeoutMs);
        return reply.empty() ? std::nullopt : std::optional<std::string>{reply};
    }

    std::string AdbReplyState(const std::string& reply)
    {
        if (reply.size() < 4)
        {
            return {};
        }
        // The command word is the first four bytes, little-endian.
        const std::string head = reply.substr(0, 4);
        if (head == std::string("CNXN", 4))
        {
            // It connected with no authorization at all.
            return "no-auth";
        }
        if (head == std::string("AUTH", 4))
        {
            // It wants the connection signed: authorization is on.
            return "open";
        }
        return {};
    }

    std::optional<std::string> AdbState(uint32_t address, int timeoutMs)
    {
        const std::string reply = Exchange(address, AdbPort, AdbConnectBanner(), 24, timeoutMs);
        if (reply.empty())
        {
            return std::nullopt;
        }
        const std::string state = AdbReplyState(reply);
        return state.empty() ? std::nullopt : std::optional<std::string>{state};
    }

    bool TelnetOpen(uint32_t address, uint16_t port, int timeoutMs)
    {
        // A telnet server greets at once (IAC options, 0xff, or a login banner).
        const std::string reply = Exchange(address, port, {}, 16, timeoutMs);
        return !reply.empty();
    }

    bool HttpUnprotected(const std::string& response)
    {
        const size_t space = response.find(' ');
        const size_t head = response.find("\r\n\r\n");
        if (space == std::string::npos || head == std::string::npos)
        {
            return false;
        }
        const std::string code = response.substr(space + 1, 3);
        std::string headers = response.substr(0, head);
        for (char& c : headers)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        // Asked to log in: 401, or sent off to a login page.
        if (code == "401" || code == "407")
        {
            return false;
        }
        if (code == "301" || code == "302" || code == "303" || code == "307" || code == "308")
        {
            return headers.find("login") == std::string::npos && headers.find("signin") == std::string::npos &&
                   headers.find("auth") == std::string::npos;
        }
        // A 200, but is it a login page? A router serves its login form at / with
        // a 200 too. Only a page with no sign of a login counts as unprotected.
        if (code != "200" || response.size() <= head + 4)
        {
            return false;
        }
        std::string body = response.substr(head + 4);
        for (char& c : body)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        for (const char* marker : {"type=\"password\"", "type='password'", "login", "log in", "sign in", "signin", "password", "authenticate", "j_security_check"})
        {
            if (body.find(marker) != std::string::npos)
            {
                return false;
            }
        }
        return true;
    }

    bool WebWithoutLogin(uint32_t address, uint16_t port, int timeoutMs)
    {
        const std::string request = "GET / HTTP/1.1\r\nHost: " + FormatIpv4(address) + "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        const std::string reply = Exchange(address, port, request, 2048, timeoutMs);
        return HttpUnprotected(reply);
    }

    std::vector<Exposure> CheckExposure(uint32_t address, const std::vector<uint16_t>& open, int timeoutMs, const std::function<bool()>& stop)
    {
        std::vector<Exposure> found;
        auto has = [&](uint16_t port) { return std::find(open.begin(), open.end(), port) != open.end(); };
        if (!stop() && has(AdbPort))
        {
            if (const std::optional<std::string> state = AdbState(address, timeoutMs); state == "no-auth")
            {
                found.push_back({"adb-no-auth", AdbPort, "ADB (Android debugging) accepts connections and asks for no authorization: anyone on the network can take the device over"});
            }
        }
        for (const uint16_t port : {uint16_t{23}, uint16_t{2323}})
        {
            if (!stop() && has(port) && TelnetOpen(address, port, timeoutMs))
            {
                found.push_back({"telnet", port, "A telnet login is open in the clear on port " + std::to_string(port)});
            }
        }
        for (const uint16_t port : {uint16_t{80}, uint16_t{8080}, uint16_t{8008}, uint16_t{443}, uint16_t{8443}})
        {
            if (!stop() && has(port) && WebWithoutLogin(address, port, timeoutMs))
            {
                found.push_back({"web-no-login", port, "A web page on port " + std::to_string(port) + " is served with no sign of a login"});
            }
        }
        return found;
    }
}
