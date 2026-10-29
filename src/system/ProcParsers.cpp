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

    std::optional<std::pair<std::string, std::string>> ContainerScope(std::string_view name)
    {
        if (!name.ends_with(".scope"))
        {
            return std::nullopt;
        }
        name.remove_suffix(6);
        if (name.starts_with("docker-"))
        {
            return std::pair{std::string("docker"), std::string(name.substr(7))};
        }
        if (name.starts_with("libpod-") && !name.starts_with("libpod-conmon-"))
        {
            return std::pair{std::string("podman"), std::string(name.substr(7))};
        }
        return std::nullopt;
    }

    namespace
    {
        // The string value after `key` (as `"key":"`) within [from, to), or empty.
        std::string StringAfter(std::string_view json, std::string_view key, size_t from, size_t to)
        {
            const size_t at = json.substr(0, to).find(key, from);
            if (at == std::string_view::npos)
            {
                return {};
            }
            const size_t start = at + key.size();
            size_t end = json.find('"', start);
            if (end == std::string_view::npos || end > to)
            {
                return {};
            }
            // An escaped string inside a string ends in \".
            if (end > start && json[end - 1] == '\\')
            {
                --end;
            }
            return std::string(json.substr(start, end - start));
        }

        // Each object of a list, found by its id key, with the given fields.
        std::vector<ContainerName> Names(std::string_view json, std::string_view idKey, std::string_view namesKey, std::string_view imageKey)
        {
            std::vector<ContainerName> names;
            size_t at = json.find(idKey);
            while (at != std::string_view::npos)
            {
                const size_t next = json.find(idKey, at + idKey.size());
                const size_t end = next == std::string_view::npos ? json.size() : next;
                ContainerName container;
                container.id = StringAfter(json, idKey, at, end);
                container.name = StringAfter(json, namesKey, at, end);
                if (container.name.starts_with('/'))
                {
                    container.name.erase(0, 1);
                }
                container.image = StringAfter(json, imageKey, at, end);
                if (!container.id.empty())
                {
                    names.push_back(std::move(container));
                }
                at = next;
            }
            return names;
        }
    }

    std::vector<ContainerName> DockerNames(std::string_view json)
    {
        return Names(json, "\"Id\":\"", "\"Names\":[\"", "\"Image\":\"");
    }

    std::vector<ContainerName> PodmanNames(std::string_view json)
    {
        // The image's name sits in a JSON string inside the JSON, escaped.
        return Names(json, "\"id\":\"", "\"names\":[\"", "\\\"image-name\\\":\\\"");
    }

    std::string AppName(std::string_view unit)
    {
        std::string name(unit);
        const bool scope = name.ends_with(".scope");
        for (std::string_view suffix : {".scope", ".service", ".slice"})
        {
            if (name.ends_with(suffix))
            {
                name.resize(name.size() - suffix.size());
                break;
            }
        }
        if (const size_t at = name.find('@'); at != std::string::npos)
        {
            name.resize(at);
        }
        // A scope ends in the pid that started it.
        if (const size_t dash = name.rfind('-'); scope && dash != std::string::npos && dash + 1 < name.size() &&
            std::all_of(name.begin() + static_cast<long>(dash) + 1, name.end(), [](char c) { return c >= '0' && c <= '9'; }))
        {
            name.resize(dash);
        }
        // Escaped dashes (\x2d) are part of the name, plain ones separate
        // the launcher's prefixes from it.
        if (name.starts_with("app-"))
        {
            name.erase(0, 4);
            for (std::string_view launcher : {"gnome-", "flatpak-"})
            {
                if (name.starts_with(launcher))
                {
                    name.erase(0, launcher.size());
                    break;
                }
            }
        }
        else if (name.starts_with("dbus-"))
        {
            // "dbus-:1.2-org.example.Service"
            const size_t dash = name.find('-', 5);
            name.erase(0, dash == std::string::npos ? 5 : dash + 1);
        }

        std::string plain;
        for (size_t i = 0; i < name.size(); ++i)
        {
            if (name[i] == '\\' && i + 3 < name.size() && name[i + 1] == 'x')
            {
                plain += static_cast<char>(std::strtol(name.substr(i + 2, 2).c_str(), nullptr, 16));
                i += 3;
            }
            else
            {
                plain += name[i];
            }
        }

        // Reverse-DNS ids drop their domain: "org.mozilla.firefox" → "firefox".
        const size_t first = plain.find('.');
        const size_t second = first == std::string::npos ? first : plain.find('.', first + 1);
        if (second != std::string::npos && second + 1 < plain.size() && first >= 2 && first <= 3 &&
            std::all_of(plain.begin(), plain.begin() + static_cast<long>(first), [](char c) { return c >= 'a' && c <= 'z'; }))
        {
            plain.erase(0, second + 1);
        }
        return plain;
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
        s.exposed = current.exposed;
        const int retransmitted = Delta(current.retransSegs, previous.retransSegs);
        const int sent = Delta(current.outSegs, previous.outSegs);
        s.retransmit = sent > 0 ? std::min(1.0f, static_cast<float>(retransmitted) / static_cast<float>(sent)) : 0;
        for (const SystemSample::LinkState& state : current.links)
        {
            NetLink link{state.name, state.up, state.vpn, 0, 0};
            const auto now = current.linkFaults.find(state.name);
            const auto before = previous.linkFaults.find(state.name);
            if (now != current.linkFaults.end() && before != previous.linkFaults.end())
            {
                link.errors = static_cast<uint64_t>(Delta(now->second.first, before->second.first));
                link.drops = static_cast<uint64_t>(Delta(now->second.second, before->second.second));
            }
            s.links.push_back(std::move(link));
        }

        s.cpuPressure = current.cpuPressure;
        s.ioPressure = current.ioPressure;
        s.oomKills = Delta(current.oomKills, previous.oomKills);
        s.packageTemp = current.packageTemp;
        s.throttling = current.throttles > previous.throttles;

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

        std::map<std::string, uint64_t> usageBefore;
        for (const SystemSample::Unit& unit : previous.units)
        {
            usageBefore[unit.name] = unit.cpuUsec;
        }
        std::map<std::string, RunningApp> apps;
        for (const SystemSample::Unit& unit : current.units)
        {
            RunningApp& app = apps[AppName(unit.name)];
            const auto before = usageBefore.find(unit.name);
            if (before != usageBefore.end() && unit.cpuUsec >= before->second)
            {
                app.cpu += static_cast<float>(static_cast<double>(unit.cpuUsec - before->second) / (seconds * 1e6));
            }
            app.memory += unit.memory;
            app.processes += unit.processes;
        }
        for (auto& [name, app] : apps)
        {
            app.name = name;
            s.apps.push_back(std::move(app));
        }

        std::map<std::string, uint64_t> containerUsage;
        for (const SystemSample::Container& container : previous.containers)
        {
            containerUsage[container.id] = container.cpuUsec;
        }
        for (const SystemSample::Container& container : current.containers)
        {
            RunningContainer running{container.name, container.image, container.engine, container.memory, 0, container.processes};
            const auto before = containerUsage.find(container.id);
            if (before != containerUsage.end() && container.cpuUsec >= before->second)
            {
                running.cpu = static_cast<float>(static_cast<double>(container.cpuUsec - before->second) / (seconds * 1e6));
            }
            s.containers.push_back(std::move(running));
        }
        return s;
    }
}
