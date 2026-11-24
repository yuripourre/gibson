#include "Sampler.h"

#include "CommandLaunch.h"
#include "probes/AppProbe.h"
#include "probes/ContainerProbe.h"
#include "probes/CpuProbe.h"
#include "probes/DiskProbe.h"
#include "probes/LinkProbe.h"
#include "probes/MemoryProbe.h"
#include "probes/NetworkProbe.h"
#include "probes/PressureProbe.h"
#include "probes/ServiceProbe.h"
#include "probes/SocketOwnerProbe.h"
#include "probes/ThermalProbe.h"
#include "probes/VideoProbe.h"

#include <glib.h>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace Gibson
{
    SystemSample Sampler::Read(int64_t time)
    {
        SystemSample sample;
        sample.time = time;
        for (const auto& probe : m_probes)
        {
            probe->Read(sample);
        }
        return sample;
    }

    std::string UserManagerCgroup(const HostFiles& files)
    {
#ifdef _WIN32
        (void)files;
        return {};
#else
        const std::string apps = CgroupBase(files.Read("/proc/self/cgroup"), getuid());
        return apps.substr(0, apps.size() - std::string_view("app.slice/").size());
#endif
    }

    namespace
    {
        // Where Claude Code keeps a file about each session it runs.
        std::string ClaudeSessionsDir()
        {
#ifdef _WIN32
            return {};
#else
            return std::string(g_get_home_dir()) + "/.claude/sessions/";
#endif
        }
    }

    std::vector<std::unique_ptr<Probe>> MakeHostProbes(const HostFiles& files)
    {
        const std::string manager = UserManagerCgroup(files);
        std::vector<std::unique_ptr<Probe>> probes;
        probes.push_back(std::make_unique<MemoryProbe>(files));
        probes.push_back(std::make_unique<PressureProbe>(files));
        probes.push_back(std::make_unique<CpuProbe>(files));
        probes.push_back(std::make_unique<ThermalProbe>(files));
        probes.push_back(std::make_unique<VideoProbe>(files));
        probes.push_back(std::make_unique<NetworkProbe>(files));
        probes.push_back(std::make_unique<SocketOwnerProbe>(files, manager));
        probes.push_back(std::make_unique<LinkProbe>(files));
        probes.push_back(std::make_unique<DiskProbe>(files));
        probes.push_back(std::make_unique<AppProbe>(files, manager, ClaudeSessionsDir()));
        probes.push_back(std::make_unique<ContainerProbe>(files, manager, AskDockerSocket));
#ifndef __APPLE__
        // systemd's units, over the system bus; macOS has neither.
        probes.push_back(std::make_unique<ServiceProbe>());
#endif
        return probes;
    }
}
