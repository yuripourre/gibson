#pragma once

// Reads the machine into a sample, one probe at a time.

#include "HostFiles.h"
#include "probes/Probe.h"

#include <memory>
#include <vector>

namespace Gibson
{
    class Sampler
    {
    public:
        explicit Sampler(std::vector<std::unique_ptr<Probe>> probes)
            : m_probes{std::move(probes)}
        {
        }

        // Everything the probes read, stamped with `time` (µs, monotonic).
        SystemSample Read(int64_t time);

    private:
        std::vector<std::unique_ptr<Probe>> m_probes;
    };

    // Every probe gibson uses, reading through `files` (which must outlive
    // them). To watch something new, add a probe here.
    std::vector<std::unique_ptr<Probe>> MakeHostProbes(const HostFiles& files);

    // The user's service manager's cgroup ("/sys/fs/cgroup/…/user@1000.service/"),
    // from /proc/self/cgroup.
    std::string UserManagerCgroup(const HostFiles& files);
}
