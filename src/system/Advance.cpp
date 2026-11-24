#include "Advance.h"

#include "CgroupParsers.h"

#include <algorithm>
#include <climits>
#include <map>

namespace Gibson
{
    namespace
    {
        int Delta(uint64_t now, uint64_t before)
        {
            return now >= before ? static_cast<int>(std::min<uint64_t>(now - before, INT_MAX)) : 0;
        }

        // Cores' worth of CPU used between two cgroup readings.
        float CpuShare(uint64_t now, const std::map<std::string, uint64_t>& before, const std::string& key, double seconds)
        {
            const auto found = before.find(key);
            if (found == before.end() || now < found->second)
            {
                return 0;
            }
            return static_cast<float>(static_cast<double>(now - found->second) / (seconds * 1e6));
        }
    }

    double SecondsBetween(const SystemSample& previous, const SystemSample& current)
    {
        return std::max(0.05, static_cast<double>(current.time - previous.time) / 1e6);
    }

    void AdvanceMemory(const SystemSample& previous, const SystemSample& current, SystemSnapshot& s)
    {
        s.memTotal = current.memTotal;
        s.memUsed = std::max(0.0, current.memTotal - current.memAvailable);
        s.swapTotal = current.swapTotal;
        s.swapUsed = std::max(0.0, current.swapTotal - current.swapFree);
        s.memPressure = current.memPressure;
        s.oomKills = Delta(current.oomKills, previous.oomKills);
    }

    void AdvanceCpu(const SystemSample& previous, const SystemSample& current, SystemSnapshot& s)
    {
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
        s.cpuPressure = current.cpuPressure;
        s.packageTemp = current.packageTemp;
        s.throttling = current.throttles > previous.throttles;
    }

    void AdvanceNetwork(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& s)
    {
        s.rxRate = current.rx >= previous.rx ? static_cast<double>(current.rx - previous.rx) / seconds : 0;
        s.txRate = current.tx >= previous.tx ? static_cast<double>(current.tx - previous.tx) / seconds : 0;
        s.activeOpens = Delta(current.activeOpens, previous.activeOpens);
        s.passiveOpens = Delta(current.passiveOpens, previous.passiveOpens);
        s.attemptFails = Delta(current.attemptFails, previous.attemptFails);
        s.resets = Delta(current.resets, previous.resets);
        s.sockets = current.sockets;
        s.listening = current.listening;
        s.exposed = current.exposed;
        s.listenerOwners = current.listenerOwners;
        const int retransmitted = Delta(current.retransSegs, previous.retransSegs);
        const int sent = Delta(current.outSegs, previous.outSegs);
        s.retransmit = sent > 0 ? std::min(1.0f, static_cast<float>(retransmitted) / static_cast<float>(sent)) : 0;
        for (const SystemSample::LinkState& state : current.links)
        {
            NetLink link{state.name, state.up, state.vpn, 0, 0, state.wireless};
            const auto now = current.linkFaults.find(state.name);
            const auto before = previous.linkFaults.find(state.name);
            if (now != current.linkFaults.end() && before != previous.linkFaults.end())
            {
                link.errors = static_cast<uint64_t>(Delta(now->second.first, before->second.first));
                link.drops = static_cast<uint64_t>(Delta(now->second.second, before->second.second));
            }
            s.links.push_back(std::move(link));
        }
    }

    void AdvanceDisks(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& s)
    {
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
        s.ioPressure = current.ioPressure;
    }

    void AdvanceApps(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& s)
    {
        std::map<std::string, uint64_t> before;
        for (const SystemSample::Unit& unit : previous.units)
        {
            before[unit.name] = unit.cpuUsec;
        }
        std::map<std::string, RunningApp> apps;
        std::map<std::string, std::string> foreground;
        std::map<std::string, bool> mixed;
        for (const SystemSample::Unit& unit : current.units)
        {
            const std::string name = AppName(unit.name);
            RunningApp& app = apps[name];
            if (app.desktopId.empty())
            {
                app.desktopId = unit.desktopId.empty() ? AppDesktopId(unit.name) : unit.desktopId;
            }
            if (app.iconFile.empty())
            {
                app.iconFile = unit.iconFile;
            }
            if (!unit.foreground.empty())
            {
                const auto known = foreground.find(name);
                if (known == foreground.end())
                {
                    foreground[name] = unit.foreground;
                }
                else if (known->second != unit.foreground)
                {
                    mixed[name] = true;
                }
            }
            app.claude.insert(app.claude.end(), unit.claude.begin(), unit.claude.end());
            app.cpu += CpuShare(unit.cpuUsec, before, unit.name, seconds);
            app.memory += unit.memory;
            app.processes += unit.processes;
        }
        for (auto& [name, app] : apps)
        {
            if (!mixed[name])
            {
                app.foreground = foreground[name];
            }
            app.name = name;
            s.apps.push_back(std::move(app));
        }
    }

    void AdvanceContainers(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& s)
    {
        std::map<std::string, uint64_t> before;
        for (const SystemSample::Container& container : previous.containers)
        {
            before[container.id] = container.cpuUsec;
        }
        for (const SystemSample::Container& container : current.containers)
        {
            s.containers.push_back({container.name, container.image, container.engine, container.memory,
                CpuShare(container.cpuUsec, before, container.id, seconds), container.processes});
        }
    }

    void AdvanceServices(const SystemSample& previous, const SystemSample& current, SystemSnapshot& s)
    {
        (void)previous;
        s.services = current.services;
    }

    void AdvanceVideo(const SystemSample& previous, const SystemSample& current, SystemSnapshot& s)
    {
        (void)previous;
        s.gpus = current.gpus;
        for (VideoMemory& gpu : s.gpus)
        {
            gpu.used = std::min(gpu.used, gpu.total);
        }
    }

    const std::vector<AdvanceStep>& BuiltinAdvanceSteps()
    {
        static const std::vector<AdvanceStep> steps{
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceMemory(in.previous, in.current, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceCpu(in.previous, in.current, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceNetwork(in.previous, in.current, in.seconds, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceDisks(in.previous, in.current, in.seconds, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceApps(in.previous, in.current, in.seconds, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceContainers(in.previous, in.current, in.seconds, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceServices(in.previous, in.current, s); },
            [](const AdvanceInput& in, SystemSnapshot& s) { AdvanceVideo(in.previous, in.current, s); },
        };
        return steps;
    }

    SystemSnapshot Advance(const SystemSample& previous, const SystemSample& current, const std::vector<AdvanceStep>& steps)
    {
        const AdvanceInput input{previous, current, SecondsBetween(previous, current)};
        SystemSnapshot snapshot;
        for (const AdvanceStep step : steps)
        {
            step(input, snapshot);
        }
        return snapshot;
    }
}
