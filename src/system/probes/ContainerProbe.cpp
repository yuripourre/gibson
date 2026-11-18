#include "ContainerProbe.h"

#include "Text.h"

#include <gio/gio.h>
#ifndef _WIN32
#include <gio/gunixsocketaddress.h>
#endif

namespace Gibson
{
    namespace
    {
        constexpr size_t ShortId = 12;
    }

#ifndef _WIN32
    std::string AskDockerSocket()
    {
        g_autoptr(GSocketClient) client = g_socket_client_new();
        g_socket_client_set_timeout(client, 1);
        g_autoptr(GSocketAddress) address = g_unix_socket_address_new("/var/run/docker.sock");
        g_autoptr(GSocketConnection) connection = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(address), nullptr, nullptr);
        if (connection == nullptr)
        {
            return {};
        }
        const char request[] = "GET /containers/json HTTP/1.0\r\nHost: docker\r\n\r\n";
        GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
        if (!g_output_stream_write_all(out, request, sizeof(request) - 1, nullptr, nullptr, nullptr))
        {
            return {};
        }
        // HTTP/1.0: the daemon closes the connection after the body.
        GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
        std::string response;
        char buffer[8192];
        gssize read = 0;
        while ((read = g_input_stream_read(in, buffer, sizeof(buffer), nullptr, nullptr)) > 0 && response.size() < 4 << 20)
        {
            response.append(buffer, static_cast<size_t>(read));
        }
        const size_t body = response.find("\r\n\r\n");
        return body == std::string::npos ? std::string{} : response.substr(body + 4);
    }
#endif

    ContainerProbe::ContainerProbe(const HostFiles& files, std::string manager, AskDocker askDocker)
        : m_files{files}
        , m_manager{std::move(manager)}
        , m_askDocker{std::move(askDocker)}
    {
    }

    void ContainerProbe::ListScopes(const std::string& dir, std::vector<SystemSample::Container>& out) const
    {
        for (const std::string& name : m_files.List(dir))
        {
            const auto scope = ContainerScope(name);
            if (!scope || out.size() >= MaxContainers)
            {
                continue;
            }
            const std::string path = dir + name + "/";
            const int processes = static_cast<int>(ToNumber(m_files.Read(path + "pids.current")));
            if (processes == 0)
            {
                continue;
            }
            SystemSample::Container container;
            container.engine = scope->first;
            container.id = scope->second;
            container.cpuUsec = ValueOf(m_files.Read(path + "cpu.stat"), "usage_usec");
            container.memory = static_cast<double>(ToNumber(m_files.Read(path + "memory.current")));
            container.processes = processes;
            out.push_back(std::move(container));
        }
    }

    std::vector<ContainerName> ContainerProbe::AskPodman() const
    {
        std::vector<ContainerName> names;
        g_autofree char* user = g_build_filename(g_get_user_data_dir(), "containers", "storage", "overlay-containers", "containers.json", nullptr);
        for (const std::string& path : {std::string(user), std::string("/var/lib/containers/storage/overlay-containers/containers.json")})
        {
            for (ContainerName& name : PodmanNames(m_files.Read(path)))
            {
                names.push_back(std::move(name));
            }
        }
        return names;
    }

    void ContainerProbe::LearnNames(const std::vector<SystemSample::Container>& containers)
    {
        bool askDocker = false, askPodman = false;
        for (const SystemSample::Container& container : containers)
        {
            if (!m_known.count(container.id) && !m_asked.count(container.id))
            {
                (container.engine == "docker" ? askDocker : askPodman) = true;
            }
        }
        if (askDocker || askPodman)
        {
            std::vector<ContainerName> names = askDocker && m_askDocker ? DockerNames(m_askDocker()) : std::vector<ContainerName>{};
            if (askPodman)
            {
                for (ContainerName& name : AskPodman())
                {
                    names.push_back(std::move(name));
                }
            }
            for (ContainerName& name : names)
            {
                m_known[name.id] = std::move(name);
            }
            // A container the engines could not name is not asked about again.
            for (const SystemSample::Container& container : containers)
            {
                m_asked.insert(container.id);
            }
        }
        // Forget containers that are gone.
        std::set<std::string> running;
        for (const SystemSample::Container& container : containers)
        {
            running.insert(container.id);
        }
        std::erase_if(m_known, [&](const auto& entry) { return !running.count(entry.first); });
        std::erase_if(m_asked, [&](const std::string& id) { return !running.count(id); });
    }

#ifndef _WIN32
    void ContainerProbe::Read(SystemSample& sample)
    {
        std::vector<SystemSample::Container> containers;
        ListScopes("/sys/fs/cgroup/system.slice/", containers);
        ListScopes("/sys/fs/cgroup/machine.slice/", containers);
        ListScopes(m_manager + "user.slice/", containers);
        LearnNames(containers);
        for (SystemSample::Container& container : containers)
        {
            if (const auto found = m_known.find(container.id); found != m_known.end())
            {
                container.name = found->second.name;
                container.image = found->second.image;
            }
            if (container.name.empty())
            {
                container.name = container.id.substr(0, ShortId);
            }
        }
        sample.containers = std::move(containers);
    }
#endif
}
