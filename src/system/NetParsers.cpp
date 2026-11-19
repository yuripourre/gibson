#include "NetParsers.h"

#include "Text.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

#include <cstdlib>
#include <cstring>

namespace Gibson
{
    namespace
    {
        uint64_t Hex(std::string_view text)
        {
            return std::strtoull(std::string(text).c_str(), nullptr, 16);
        }
    }

    std::map<std::string, NetCounters> ParseNetDevices(std::string_view text)
    {
        std::map<std::string, NetCounters> devices;
        for (const std::string& line : Lines(text))
        {
            const size_t colon = line.find(':');
            if (colon == std::string::npos)
            {
                continue;
            }
            const auto name = Words(std::string_view(line).substr(0, colon));
            const auto fields = Words(std::string_view(line).substr(colon + 1));
            // bytes packets errs drop fifo frame compressed multicast, received then sent.
            if (name.empty() || fields.size() < 12)
            {
                continue;
            }
            devices[name[0]] = {ToNumber(fields[0]), ToNumber(fields[8]), ToNumber(fields[2]) + ToNumber(fields[10]),
                ToNumber(fields[3]) + ToNumber(fields[11])};
        }
        return devices;
    }

    std::pair<uint64_t, uint64_t> ParseNetDev(std::string_view text)
    {
        uint64_t rx = 0, tx = 0;
        for (const auto& [name, counters] : ParseNetDevices(text))
        {
            if (name != "lo")
            {
                rx += counters.rx;
                tx += counters.tx;
            }
        }
        return {rx, tx};
    }

    TcpCounters ParseTcpSnmp(std::string_view text)
    {
        // A "Tcp:" header line, then a "Tcp:" values line.
        TcpCounters counters;
        std::vector<std::string> header;
        for (const std::string& line : Lines(text))
        {
            if (line.rfind("Tcp:", 0) != 0)
            {
                continue;
            }
            const auto words = Words(line);
            if (header.empty())
            {
                header = words;
                continue;
            }
            for (size_t i = 1; i < words.size() && i < header.size(); ++i)
            {
                const uint64_t value = ToNumber(words[i]);
                if (header[i] == "ActiveOpens")
                {
                    counters.activeOpens = value;
                }
                else if (header[i] == "PassiveOpens")
                {
                    counters.passiveOpens = value;
                }
                else if (header[i] == "AttemptFails")
                {
                    counters.attemptFails = value;
                }
                else if (header[i] == "EstabResets")
                {
                    counters.resets = value;
                }
                else if (header[i] == "RetransSegs")
                {
                    counters.retransSegs = value;
                }
                else if (header[i] == "OutSegs")
                {
                    counters.outSegs = value;
                }
            }
            break;
        }
        return counters;
    }

    std::optional<Address> ParseAddress(std::string_view text, bool v6)
    {
        const size_t colon = text.find(':');
        if (colon == std::string_view::npos)
        {
            return std::nullopt;
        }
        Address result;
        result.port = static_cast<int>(Hex(text.substr(colon + 1)));
        char buffer[INET6_ADDRSTRLEN] = {};
        if (!v6)
        {
            in_addr addr{};
            addr.s_addr = static_cast<uint32_t>(Hex(text.substr(0, colon)));
            inet_ntop(AF_INET, &addr, buffer, sizeof(buffer));
            result.loopback = (ntohl(addr.s_addr) >> 24) == 127;
        }
        else
        {
            if (colon != 32)
            {
                return std::nullopt;
            }
            in6_addr addr{};
            for (size_t i = 0; i < 4; ++i)
            {
                const auto word = static_cast<uint32_t>(Hex(text.substr(i * 8, 8)));
                std::memcpy(&addr.s6_addr[i * 4], &word, 4);
            }
            if (IN6_IS_ADDR_V4MAPPED(&addr))
            {
                in_addr v4{};
                std::memcpy(&v4.s_addr, &addr.s6_addr[12], 4);
                inet_ntop(AF_INET, &v4, buffer, sizeof(buffer));
                result.loopback = addr.s6_addr[12] == 127;
            }
            else
            {
                inet_ntop(AF_INET6, &addr, buffer, sizeof(buffer));
                result.loopback = IN6_IS_ADDR_LOOPBACK(&addr);
            }
        }
        result.address = buffer;
        return result;
    }

    void ParseTcpTable(std::string_view text, bool v6, size_t maxSockets, TcpTable& table)
    {
        const auto lines = Lines(text);
        // The first line is the column header.
        for (size_t i = 1; i < lines.size(); ++i)
        {
            const auto words = Words(lines[i]);
            if (words.size() < 10)
            {
                continue;
            }
            // 0x0A: LISTEN; 0x01 ESTABLISHED, 0x02 SYN_SENT, 0x03 SYN_RECV.
            const int state = static_cast<int>(Hex(words[3]));
            const auto local = ParseAddress(words[1], v6);
            const auto remote = ParseAddress(words[2], v6);
            if (!local || !remote)
            {
                continue;
            }
            if (state == 0x0A)
            {
                table.listening.insert(local->port);
                // Columns 7 and 9: uid and inode.
                table.listeners.push_back({local->port, ToNumber(words[9]), static_cast<unsigned>(ToNumber(words[7]))});
                if (!local->loopback)
                {
                    table.exposed.insert(local->port);
                }
                continue;
            }
            if ((state < 1 || state > 3) || remote->loopback || table.sockets.size() >= maxSockets)
            {
                continue;
            }
            Socket socket;
            socket.remote = remote->address;
            socket.remotePort = remote->port;
            socket.localPort = local->port;
            socket.established = state == 1;
            socket.outgoing = state != 3;
            socket.inode = ToNumber(words[9]);
            table.sockets.push_back(std::move(socket));
        }
    }

    void MarkIncoming(TcpTable& table)
    {
        for (Socket& socket : table.sockets)
        {
            if (table.listening.count(socket.localPort))
            {
                socket.outgoing = false;
            }
        }
    }
}
