#include "ProcParsers.h"

#include "Text.h"

#include <glib.h>

#include <arpa/inet.h>

#include <algorithm>
#include <climits>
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

        int Delta(uint64_t now, uint64_t before)
        {
            return now >= before ? static_cast<int>(std::min<uint64_t>(now - before, INT_MAX)) : 0;
        }
    }

    MemInfo ParseMeminfo(std::string_view text)
    {
        MemInfo info;
        for (const std::string& line : Lines(text))
        {
            const auto words = Words(line);
            if (words.size() < 2)
            {
                continue;
            }
            const double bytes = std::strtod(words[1].c_str(), nullptr) * 1024;
            if (words[0] == "MemTotal:")
            {
                info.total = bytes;
            }
            else if (words[0] == "MemAvailable:")
            {
                info.available = bytes;
            }
            else if (words[0] == "SwapTotal:")
            {
                info.swapTotal = bytes;
            }
            else if (words[0] == "SwapFree:")
            {
                info.swapFree = bytes;
            }
        }
        return info;
    }

    double ParsePressure(std::string_view text)
    {
        const size_t avg = text.find("avg10=");
        return avg == std::string_view::npos ? 0 : std::strtod(std::string(text.substr(avg + 6)).c_str(), nullptr);
    }

    std::vector<std::pair<uint64_t, uint64_t>> ParseCpuStat(std::string_view text)
    {
        std::vector<std::pair<uint64_t, uint64_t>> rows;
        for (const std::string& line : Lines(text))
        {
            if (line.rfind("cpu", 0) != 0)
            {
                break;
            }
            const auto words = Words(line);
            uint64_t total = 0;
            uint64_t idle = 0;
            for (size_t i = 1; i < words.size() && i <= 8; ++i)
            {
                const uint64_t value = ToNumber(words[i]);
                total += value;
                // idle and iowait
                if (i == 4 || i == 5)
                {
                    idle += value;
                }
            }
            rows.emplace_back(total - idle, total);
        }
        return rows;
    }

    std::pair<uint64_t, uint64_t> ParseNetDev(std::string_view text)
    {
        uint64_t rx = 0, tx = 0;
        for (const std::string& line : Lines(text))
        {
            const size_t colon = line.find(':');
            if (colon == std::string::npos)
            {
                continue;
            }
            const auto name = Words(std::string_view(line).substr(0, colon));
            const auto fields = Words(std::string_view(line).substr(colon + 1));
            if (name.empty() || name[0] == "lo" || fields.size() < 9)
            {
                continue;
            }
            rx += ToNumber(fields[0]);
            tx += ToNumber(fields[8]);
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

    std::vector<MountLine> ParseMounts(std::string_view text)
    {
        static const std::set<std::string> real = {"ext4", "ext3", "ext2", "btrfs", "xfs", "vfat", "exfat", "ntfs3", "ntfs", "f2fs", "zfs", "bcachefs"};
        std::vector<MountLine> mounts;
        for (const std::string& line : Lines(text))
        {
            const auto words = Words(line);
            if (words.size() < 3 || !real.count(words[2]))
            {
                continue;
            }
            g_autofree char* path = g_strcompress(words[1].c_str());
            mounts.push_back({words[0], path});
        }
        return mounts;
    }

    std::map<std::string, uint64_t> ParseDiskstats(std::string_view text)
    {
        std::map<std::string, uint64_t> sectors;
        for (const std::string& line : Lines(text))
        {
            // major minor name reads merged sectors-read ms writes merged sectors-written ...
            const auto words = Words(line);
            if (words.size() >= 10)
            {
                sectors[words[2]] = ToNumber(words[5]) + ToNumber(words[9]);
            }
        }
        return sectors;
    }

    SystemSnapshot Advance(const SystemSample& previous, const SystemSample& current)
    {
        const double seconds = std::max(0.05, static_cast<double>(current.time - previous.time) / 1e6);

        SystemSnapshot s;
        s.memTotal = current.memTotal;
        s.memUsed = std::max(0.0, current.memTotal - current.memAvailable);
        s.swapTotal = current.swapTotal;
        s.swapUsed = std::max(0.0, current.swapTotal - current.swapFree);
        s.memPressure = current.memPressure;

        for (size_t i = 0; i < current.cpu.size() && i < previous.cpu.size(); ++i)
        {
            const auto [busy, total] = current.cpu[i];
            const auto [busyBefore, totalBefore] = previous.cpu[i];
            const double span = total > totalBefore ? static_cast<double>(total - totalBefore) : 0;
            const float load = span > 0 && busy >= busyBefore ? static_cast<float>(static_cast<double>(busy - busyBefore) / span) : 0;
            if (i == 0)
            {
                s.cpu = std::clamp(load, 0.0f, 1.0f);
            }
            else
            {
                s.cores.push_back(std::clamp(load, 0.0f, 1.0f));
            }
        }

        s.rxRate = current.rx >= previous.rx ? static_cast<double>(current.rx - previous.rx) / seconds : 0;
        s.txRate = current.tx >= previous.tx ? static_cast<double>(current.tx - previous.tx) / seconds : 0;
        s.activeOpens = Delta(current.activeOpens, previous.activeOpens);
        s.passiveOpens = Delta(current.passiveOpens, previous.passiveOpens);
        s.attemptFails = Delta(current.attemptFails, previous.attemptFails);
        s.resets = Delta(current.resets, previous.resets);
        s.sockets = current.sockets;
        s.listening = current.listening;

        for (const SystemSample::Mount& mount : current.mounts)
        {
            Disk disk{mount.path, mount.total, mount.used, 0};
            const auto now = current.sectors.find(mount.device);
            const auto before = previous.sectors.find(mount.device);
            if (now != current.sectors.end() && before != previous.sectors.end() && now->second >= before->second)
            {
                disk.ioRate = static_cast<double>(now->second - before->second) * 512.0 / seconds;
            }
            s.disks.push_back(std::move(disk));
        }
        return s;
    }
}
