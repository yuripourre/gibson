#include "SystemMonitor.h"

#include "CommandLaunch.h"
#include "Containers.h"
#include "ProcParsers.h"
#include "Sensors.h"
#include "Text.h"

#include <gio/gio.h>

#include <sys/statvfs.h>
#include <unistd.h>

#include <climits>
#include <cstdlib>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxSockets = 512;
        constexpr size_t MaxDisks = 6;
        constexpr size_t MaxUnits = 160;

        // Each mounted disk once, with its size; parsing is in ProcParsers.
        std::vector<SystemSample::Mount> ReadMounts()
        {
            std::vector<SystemSample::Mount> mounts;
            std::set<std::string> devices;
            for (const MountLine& line : ParseMounts(ReadText("/proc/self/mounts")))
            {
                if (devices.count(line.device) || mounts.size() >= MaxDisks)
                {
                    continue;
                }
                struct statvfs stats{};
                if (statvfs(line.path.c_str(), &stats) != 0 || stats.f_blocks == 0)
                {
                    continue;
                }
                devices.insert(line.device);
                // /dev/mapper/luks-… → dm-0, as /proc/diskstats names it.
                char resolved[PATH_MAX];
                const char* device = realpath(line.device.c_str(), resolved) ? resolved : line.device.c_str();
                g_autofree char* base = g_path_get_basename(device);
                const double block = static_cast<double>(stats.f_frsize);
                mounts.push_back({line.path, base, static_cast<double>(stats.f_blocks) * block,
                    static_cast<double>(stats.f_blocks - stats.f_bfree) * block});
            }
            return mounts;
        }

        // The user's service manager's cgroup, ending in '/'.
        const std::string& UserManager()
        {
            static const std::string manager = [] {
                std::string apps = CgroupBase(ReadText("/proc/self/cgroup"), getuid());
                return apps.substr(0, apps.size() - std::string_view("app.slice/").size());
            }();
            return manager;
        }

        // The user's apps and session services: one cgroup each, read whole
        // (a slice counts everything under it), a few tiny files apiece.
        std::vector<SystemSample::Unit> ReadUnits()
        {
            const std::string& manager = UserManager();
            std::vector<SystemSample::Unit> units;
            for (const char* slice : {"app.slice/", "session.slice/"})
            {
                const std::string dir = manager + slice;
                g_autoptr(GDir) children = g_dir_open(dir.c_str(), 0, nullptr);
                const char* child = nullptr;
                while (children != nullptr && (child = g_dir_read_name(children)) != nullptr && units.size() < MaxUnits)
                {
                    const std::string name = child;
                    // Commands show as commands.
                    if (name.starts_with("gibson-cmd-") ||
                        !(name.ends_with(".scope") || name.ends_with(".service") || name.ends_with(".slice")))
                    {
                        continue;
                    }
                    const std::string path = dir + name + "/";
                    const int processes = static_cast<int>(ToNumber(ReadText(path + "pids.current")));
                    if (processes == 0)
                    {
                        continue;
                    }
                    units.push_back({name, ValueOf(ReadText(path + "cpu.stat"), "usage_usec"),
                        static_cast<double>(ToNumber(ReadText(path + "memory.current"))), processes});
                }
            }
            return units;
        }

        SystemSample* ReadSample()
        {
            auto* sample = new SystemSample;
            sample->time = g_get_monotonic_time();

            const MemInfo memory = ParseMeminfo(ReadText("/proc/meminfo"));
            sample->memTotal = memory.total;
            sample->memAvailable = memory.available;
            sample->swapTotal = memory.swapTotal;
            sample->swapFree = memory.swapFree;
            sample->memPressure = ParsePressure(ReadText("/proc/pressure/memory"));
            sample->cpuPressure = ParsePressure(ReadText("/proc/pressure/cpu"));
            sample->ioPressure = ParsePressure(ReadText("/proc/pressure/io"));
            sample->oomKills = ValueOf(ReadText("/proc/vmstat"), "oom_kill");
            const Thermal thermal = ReadThermal();
            sample->packageTemp = thermal.packageTemp;
            sample->throttles = thermal.throttles;

            sample->cpu = ParseCpuStat(ReadText("/proc/stat"));
            for (const auto& [name, counters] : ParseNetDevices(ReadText("/proc/net/dev")))
            {
                if (name != "lo")
                {
                    sample->rx += counters.rx;
                    sample->tx += counters.tx;
                }
                sample->linkFaults[name] = {counters.errors, counters.drops};
            }
            sample->links = ReadLinks();
            const TcpCounters tcp = ParseTcpSnmp(ReadText("/proc/net/snmp"));
            sample->activeOpens = tcp.activeOpens;
            sample->passiveOpens = tcp.passiveOpens;
            sample->attemptFails = tcp.attemptFails;
            sample->resets = tcp.resets;
            sample->retransSegs = tcp.retransSegs;
            sample->outSegs = tcp.outSegs;

            TcpTable table;
            ParseTcpTable(ReadText("/proc/net/tcp"), false, MaxSockets, table);
            ParseTcpTable(ReadText("/proc/net/tcp6"), true, MaxSockets, table);
            MarkIncoming(table);
            sample->sockets = std::move(table.sockets);
            sample->listening.assign(table.listening.begin(), table.listening.end());
            sample->exposed.assign(table.exposed.begin(), table.exposed.end());

            sample->mounts = ReadMounts();
            sample->sectors = ParseDiskstats(ReadText("/proc/diskstats"));
            sample->units = ReadUnits();
            sample->containers = ReadContainers(UserManager());
            return sample;
        }

        void SampleInThread(GTask* task, gpointer, gpointer, GCancellable*)
        {
            g_task_return_pointer(task, ReadSample(), [](gpointer data) { delete static_cast<SystemSample*>(data); });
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
                std::shared_ptr<SystemSample> sample{static_cast<SystemSample*>(g_task_propagate_pointer(G_TASK(result), nullptr))};
                if (auto alive = token->lock())
                {
                    SystemMonitor* self = *alive;
                    self->m_inFlight = false;
                    if (sample && self->m_running)
                    {
                        self->Ingest(std::move(sample));
                    }
                }
                delete token;
            },
            new Token{m_token});
        g_task_run_in_thread(task, SampleInThread);
        g_object_unref(task);
    }

    void SystemMonitor::Ingest(std::shared_ptr<SystemSample> sample)
    {
        std::shared_ptr<SystemSample> previous = std::move(m_previous);
        m_previous = sample;
        if (!previous)
        {
            return;
        }
        m_snapshot = Advance(*previous, *sample);
        for (Disk& disk : m_snapshot.disks)
        {
            FillTrend& trend = m_trends[disk.path];
            trend.Add(sample->time, disk.used);
            disk.fullIn = trend.FullIn(sample->time, disk.used, disk.total);
        }
        m_hasSnapshot = true;
        m_changed(m_snapshot);
    }
}
