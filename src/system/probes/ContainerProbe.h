#pragma once

#include "CgroupParsers.h"
#include "Probe.h"

#include <functional>
#include <map>
#include <set>
#include <string>

namespace Gibson
{
    // Running Docker and podman containers, from their cgroups: Docker's
    // under system.slice, rootful podman's under machine.slice, rootless
    // podman's under the user's manager (`manager`, ending in '/'). Names
    // come from the engines only when a container not seen before shows up:
    // one question to Docker (`askDocker` returns its container list as
    // JSON), or a read of podman's containers.json. Containers they cannot
    // name keep their short id.
    class ContainerProbe : public Probe
    {
    public:
        static constexpr size_t MaxContainers = 64;
        using AskDocker = std::function<std::string()>;

        ContainerProbe(const HostFiles& files, std::string manager, AskDocker askDocker);
        void Read(SystemSample& sample) override;

    private:
        void ListScopes(const std::string& dir, std::vector<SystemSample::Container>& out) const;
        void LearnNames(const std::vector<SystemSample::Container>& containers);
        std::vector<ContainerName> AskPodman() const;

        const HostFiles& m_files;
        std::string m_manager;
        AskDocker m_askDocker;
        std::map<std::string, ContainerName> m_known;
        // Containers the engines were asked about, so they are asked once.
        std::set<std::string> m_asked;
    };

    // Docker's container list over /var/run/docker.sock, or empty when
    // Docker is not there to ask (1 s timeout).
    std::string AskDockerSocket();
}
