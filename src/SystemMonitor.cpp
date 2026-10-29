#include "SystemMonitor.h"

#include <gio/gio.h>

#include <arpa/inet.h>
#include <sys/statvfs.h>

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

namespace Gibson
{
    struct SystemMonitor::Raw
    {
        gint64 time{};
        double memTotal{}, memAvailable{}, swapTotal{}, swapFree{}, memPressure{};
        // Per row of /proc/stat ("cpu", then "cpu0"...): busy and total jiffies.
        std::vector<std::pair<uint64_t, uint64_t>> cpu;
        uint64_t rx{}, tx{};
        uint64_t activeOpens{}, passiveOpens{}, attemptFails{}, resets{};
        std::vector<Socket> sockets;
        std::vector<int> listening;
        struct Mount
        {
            std::string path;
            std::string device;
            double total, used;
        };
        std::vector<Mount> mounts;
        // Sectors read plus written, by block device name.
        std::map<std::string, uint64_t> sectors;
    };

    namespace
    {
        constexpr size_t MaxSockets = 512;
        constexpr size_t MaxDisks = 6;

        std::string ReadText(const char* path)
        {
            g_autofree char* contents = nullptr;
            if (!g_file_get_contents(path, &contents, nullptr, nullptr))
            {
                return {};
            }
            return contents;
        }

        std::vector<std::string> Lines(const std::string& text)
        {
            std::vector<std::string> lines;
            std::istringstream stream(text);
            for (std::string line; std::getline(stream, line);)
            {
                lines.push_back(std::move(line));
            }
            return lines;
        }

        std::vector<std::string> Words(const std::string& line)
        {
            std::vector<std::string> words;
            std::istringstream stream(line);
            for (std::string word; stream >> word;)
            {
                words.push_back(std::move(word));
            }
            return words;
        }

        void ReadMemory(SystemMonitor::Raw& raw)
        {
            for (const std::string& line : Lines(ReadText("/proc/meminfo")))
            {
                const auto words = Words(line);
                if (words.size() < 2)
                {
                    continue;
                }
                const double bytes = std::strtod(words[1].c_str(), nullptr) * 1024;
                if (words[0] == "MemTotal:")
                {
                    raw.memTotal = bytes;
                }
                else if (words[0] == "MemAvailable:")
                {
                    raw.memAvailable = bytes;
                }
                else if (words[0] == "SwapTotal:")
                {
                    raw.swapTotal = bytes;
                }
                else if (words[0] == "SwapFree:")
                {
                    raw.swapFree = bytes;
                }
            }
            const std::string pressure = ReadText("/proc/pressure/memory");
            const size_t avg = pressure.find("avg10=");
            if (avg != std::string::npos)
            {
                raw.memPressure = std::strtod(pressure.c_str() + avg + 6, nullptr);
            }
        }

        void ReadCpu(SystemMonitor::Raw& raw)
        {
            for (const std::string& line : Lines(ReadText("/proc/stat")))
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
                    const uint64_t value = std::strtoull(words[i].c_str(), nullptr, 10);
                    total += value;
                    // idle and iowait
                    if (i == 4 || i == 5)
                    {
                        idle += value;
                    }
                }
                raw.cpu.emplace_back(total - idle, total);
            }
        }

        void ReadNetwork(SystemMonitor::Raw& raw)
        {
            for (const std::string& line : Lines(ReadText("/proc/net/dev")))
            {
                const size_t colon = line.find(':');
                if (colon == std::string::npos)
                {
                    continue;
                }
                const auto name = Words(line.substr(0, colon));
                const auto fields = Words(line.substr(colon + 1));
                if (name.empty() || name[0] == "lo" || fields.size() < 9)
                {
                    continue;
                }
                raw.rx += std::strtoull(fields[0].c_str(), nullptr, 10);
                raw.tx += std::strtoull(fields[8].c_str(), nullptr, 10);
            }

            // "Tcp:" header line, then "Tcp:" values line.
            std::vector<std::string> header;
            for (const std::string& line : Lines(ReadText("/proc/net/snmp")))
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
                    const uint64_t value = std::strtoull(words[i].c_str(), nullptr, 10);
                    if (header[i] == "ActiveOpens")
                    {
                        raw.activeOpens = value;
                    }
                    else if (header[i] == "PassiveOpens")
                    {
                        raw.passiveOpens = value;
                    }
                    else if (header[i] == "AttemptFails")
                    {
                        raw.attemptFails = value;
                    }
                    else if (header[i] == "EstabResets")
                    {
                        raw.resets = value;
                    }
                }
                break;
            }
        }

        // "0100007F:0277" style addresses; IPv6 is four host-order words.
        bool ParseAddress(const std::string& text, bool v6, std::string& address, int& port, bool& loopback)
        {
            const size_t colon = text.find(':');
            if (colon == std::string::npos)
            {
                return false;
            }
            port = static_cast<int>(std::strtol(text.c_str() + colon + 1, nullptr, 16));
            char buffer[INET6_ADDRSTRLEN] = {};
            if (!v6)
            {
                in_addr addr{};
                addr.s_addr = static_cast<uint32_t>(std::strtoul(text.substr(0, colon).c_str(), nullptr, 16));
                inet_ntop(AF_INET, &addr, buffer, sizeof(buffer));
                loopback = (ntohl(addr.s_addr) >> 24) == 127;
            }
            else
            {
                if (colon != 32)
                {
                    return false;
                }
                in6_addr addr{};
                for (int i = 0; i < 4; ++i)
                {
                    const uint32_t word = static_cast<uint32_t>(std::strtoul(text.substr(i * 8, 8).c_str(), nullptr, 16));
                    std::memcpy(&addr.s6_addr[i * 4], &word, 4);
                }
                if (IN6_IS_ADDR_V4MAPPED(&addr))
                {
                    in_addr v4{};
                    std::memcpy(&v4.s_addr, &addr.s6_addr[12], 4);
                    inet_ntop(AF_INET, &v4, buffer, sizeof(buffer));
                    loopback = addr.s6_addr[12] == 127;
                }
                else
                {
                    inet_ntop(AF_INET6, &addr, buffer, sizeof(buffer));
                    loopback = IN6_IS_ADDR_LOOPBACK(&addr);
                }
            }
            address = buffer;
            return true;
        }

        void ReadSockets(SystemMonitor::Raw& raw)
        {
            std::set<int> listening;
            for (const auto& [path, v6] : {std::pair{"/proc/net/tcp", false}, std::pair{"/proc/net/tcp6", true}})
            {
                const auto lines = Lines(ReadText(path));
                for (size_t i = 1; i < lines.size(); ++i)
                {
                    const auto words = Words(lines[i]);
                    if (words.size() < 10)
                    {
                        continue;
                    }
                    const int state = static_cast<int>(std::strtol(words[3].c_str(), nullptr, 16));
                    // 0x0A: LISTEN; 0x01 ESTABLISHED, 0x02 SYN_SENT, 0x03 SYN_RECV.
                    std::string local, remote;
                    int localPort = 0, remotePort = 0;
                    bool localLoop = false, remoteLoop = false;
                    if (!ParseAddress(words[1], v6, local, localPort, localLoop) ||
                        !ParseAddress(words[2], v6, remote, remotePort, remoteLoop))
                    {
                        continue;
                    }
                    if (state == 0x0A)
                    {
                        listening.insert(localPort);
                        continue;
                    }
                    if ((state < 1 || state > 3) || remoteLoop || raw.sockets.size() >= MaxSockets)
                    {
                        continue;
                    }
                    Socket socket;
                    socket.remote = remote;
                    socket.remotePort = remotePort;
                    socket.localPort = localPort;
                    socket.established = state == 1;
                    socket.outgoing = state != 3;
                    socket.inode = std::strtoull(words[9].c_str(), nullptr, 10);
                    raw.sockets.push_back(std::move(socket));
                }
            }
            raw.listening.assign(listening.begin(), listening.end());
            // Connections to a port we listen on came in.
            for (Socket& socket : raw.sockets)
            {
                if (listening.count(socket.localPort))
                {
                    socket.outgoing = false;
                }
            }
        }

        void ReadDisks(SystemMonitor::Raw& raw)
        {
            static const std::set<std::string> real = {"ext4", "ext3", "ext2", "btrfs", "xfs", "vfat", "exfat", "ntfs3", "ntfs", "f2fs", "zfs", "bcachefs"};
            std::set<std::string> devices;
            for (const std::string& line : Lines(ReadText("/proc/self/mounts")))
            {
                const auto words = Words(line);
                if (words.size() < 3 || !real.count(words[2]) || devices.count(words[0]) || raw.mounts.size() >= MaxDisks)
                {
                    continue;
                }
                g_autofree char* path = g_strcompress(words[1].c_str());
                struct statvfs stats{};
                if (statvfs(path, &stats) != 0 || stats.f_blocks == 0)
                {
                    continue;
                }
                devices.insert(words[0]);
                // /dev/mapper/luks-… → dm-0, as /proc/diskstats names it.
                char resolved[PATH_MAX];
                const char* device = realpath(words[0].c_str(), resolved) ? resolved : words[0].c_str();
                g_autofree char* base = g_path_get_basename(device);
                const double block = static_cast<double>(stats.f_frsize);
                raw.mounts.push_back({path, base, stats.f_blocks * block, (stats.f_blocks - stats.f_bfree) * block});
            }
            for (const std::string& line : Lines(ReadText("/proc/diskstats")))
            {
                const auto words = Words(line);
                if (words.size() >= 10)
                {
                    raw.sectors[words[2]] = std::strtoull(words[5].c_str(), nullptr, 10) + std::strtoull(words[9].c_str(), nullptr, 10);
                }
            }
        }

        void SampleInThread(GTask* task, gpointer, gpointer, GCancellable*)
        {
            auto* raw = new SystemMonitor::Raw;
            raw->time = g_get_monotonic_time();
            ReadMemory(*raw);
            ReadCpu(*raw);
            ReadNetwork(*raw);
            ReadSockets(*raw);
            ReadDisks(*raw);
            g_task_return_pointer(task, raw, [](gpointer data) { delete static_cast<SystemMonitor::Raw*>(data); });
        }

        int Delta(uint64_t now, uint64_t before)
        {
            return now >= before ? static_cast<int>(std::min<uint64_t>(now - before, INT_MAX)) : 0;
        }
    }

    SystemMonitor::~SystemMonitor()
    {
        // A sample still in flight finds the token gone and drops its result.
        m_token.reset();
        if (m_timer)
        {
            g_source_remove(m_timer);
        }
    }

    void SystemMonitor::Start(std::function<void(const SystemSnapshot&)> changed)
    {
        m_changed = std::move(changed);
        SetRunning(true);
    }

    void SystemMonitor::SetRunning(bool running)
    {
        if (running == m_running || !m_changed)
        {
            return;
        }
        m_running = running;
        if (running)
        {
            // Rates across a pause would be averages over the pause; start over.
            m_previous.reset();
            Sample();
            m_timer = g_timeout_add_seconds(1, &SystemMonitor::OnTimer, this);
        }
        else if (m_timer)
        {
            g_source_remove(m_timer);
            m_timer = 0;
        }
    }

    gboolean SystemMonitor::OnTimer(gpointer data)
    {
        static_cast<SystemMonitor*>(data)->Sample();
        return G_SOURCE_CONTINUE;
    }

    void SystemMonitor::Sample()
    {
        if (m_inFlight)
        {
            return;
        }
        m_inFlight = true;
        using Token = std::weak_ptr<SystemMonitor*>;
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* token = static_cast<Token*>(data);
                std::shared_ptr<Raw> raw{static_cast<Raw*>(g_task_propagate_pointer(G_TASK(result), nullptr))};
                if (auto alive = token->lock())
                {
                    SystemMonitor* self = *alive;
                    self->m_inFlight = false;
                    if (raw && self->m_running)
                    {
                        self->Ingest(std::move(raw));
                    }
                }
                delete token;
            },
            new Token{m_token});
        g_task_run_in_thread(task, SampleInThread);
        g_object_unref(task);
    }

    void SystemMonitor::Ingest(std::shared_ptr<Raw> raw)
    {
        std::shared_ptr<Raw> previous = std::move(m_previous);
        m_previous = raw;
        if (!previous)
        {
            return;
        }
        const double seconds = std::max(0.05, (raw->time - previous->time) / 1e6);

        SystemSnapshot s;
        s.memTotal = raw->memTotal;
        s.memUsed = std::max(0.0, raw->memTotal - raw->memAvailable);
        s.swapTotal = raw->swapTotal;
        s.swapUsed = std::max(0.0, raw->swapTotal - raw->swapFree);
        s.memPressure = raw->memPressure;

        for (size_t i = 0; i < raw->cpu.size() && i < previous->cpu.size(); ++i)
        {
            const auto [busy, total] = raw->cpu[i];
            const auto [busyBefore, totalBefore] = previous->cpu[i];
            const double span = total > totalBefore ? static_cast<double>(total - totalBefore) : 0;
            const float load = span > 0 && busy >= busyBefore ? static_cast<float>((busy - busyBefore) / span) : 0;
            if (i == 0)
            {
                s.cpu = std::clamp(load, 0.0f, 1.0f);
            }
            else
            {
                s.cores.push_back(std::clamp(load, 0.0f, 1.0f));
            }
        }

        s.rxRate = raw->rx >= previous->rx ? (raw->rx - previous->rx) / seconds : 0;
        s.txRate = raw->tx >= previous->tx ? (raw->tx - previous->tx) / seconds : 0;
        s.activeOpens = Delta(raw->activeOpens, previous->activeOpens);
        s.passiveOpens = Delta(raw->passiveOpens, previous->passiveOpens);
        s.attemptFails = Delta(raw->attemptFails, previous->attemptFails);
        s.resets = Delta(raw->resets, previous->resets);
        s.sockets = raw->sockets;
        s.listening = raw->listening;

        for (const Raw::Mount& mount : raw->mounts)
        {
            Disk disk{mount.path, mount.total, mount.used, 0};
            auto now = raw->sectors.find(mount.device);
            auto before = previous->sectors.find(mount.device);
            if (now != raw->sectors.end() && before != previous->sectors.end() && now->second >= before->second)
            {
                disk.ioRate = (now->second - before->second) * 512.0 / seconds;
            }
            s.disks.push_back(std::move(disk));
        }

        m_snapshot = std::move(s);
        m_hasSnapshot = true;
        m_changed(m_snapshot);
    }
}
