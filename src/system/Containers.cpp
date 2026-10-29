#include "Containers.h"

#include "Text.h"

#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>

#include <map>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxContainers = 64;
        constexpr size_t ShortId = 12;

        // The body of Docker's container list, or empty when Docker cannot be asked.
        std::string AskDocker()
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

        std::vector<ContainerName> AskPodman()
        {
            std::vector<ContainerName> names;
            g_autofree char* user =
                g_build_filename(g_get_user_data_dir(), "containers", "storage", "overlay-containers", "containers.json", nullptr);
            for (const std::string& path : {std::string(user), std::string("/var/lib/containers/storage/overlay-containers/containers.json")})
            {
                for (ContainerName& name : PodmanNames(ReadText(path)))
                {
                    names.push_back(std::move(name));
                }
            }
            return names;
        }

        void ListScopes(const std::string& dir, std::vector<SystemSample::Container>& out)
        {
            g_autoptr(GDir) children = g_dir_open(dir.c_str(), 0, nullptr);
            const char* child = nullptr;
            while (children != nullptr && (child = g_dir_read_name(children)) != nullptr && out.size() < MaxContainers)
            {
                const auto scope = ContainerScope(child);
                if (!scope)
                {
                    continue;
                }
                const std::string path = dir + child + "/";
                const int processes = static_cast<int>(ToNumber(ReadText(path + "pids.current")));
                if (processes == 0)
                {
                    continue;
                }
                SystemSample::Container container;
                container.engine = scope->first;
                container.id = scope->second;
                container.cpuUsec = ValueOf(ReadText(path + "cpu.stat"), "usage_usec");
                container.memory = static_cast<double>(ToNumber(ReadText(path + "memory.current")));
                container.processes = processes;
                out.push_back(std::move(container));
            }
        }
    }

    std::vector<SystemSample::Container> ReadContainers(const std::string& userManager)
    {
        std::vector<SystemSample::Container> containers;
        ListScopes("/sys/fs/cgroup/system.slice/", containers);
        ListScopes("/sys/fs/cgroup/machine.slice/", containers);
        ListScopes(userManager + "user.slice/", containers);

        // Only ever touched from the sampler thread, one sample at a time.
        static std::map<std::string, ContainerName> known;
        static std::set<std::string> asked;
        bool askDocker = false, askPodman = false;
        for (const SystemSample::Container& container : containers)
        {
            if (!known.count(container.id) && !asked.count(container.id))
            {
                (container.engine == "docker" ? askDocker : askPodman) = true;
            }
        }
        if (askDocker || askPodman)
        {
            std::vector<ContainerName> names = askDocker ? DockerNames(AskDocker()) : std::vector<ContainerName>{};
            if (askPodman)
            {
                for (ContainerName& name : AskPodman())
                {
                    names.push_back(std::move(name));
                }
            }
            for (ContainerName& name : names)
            {
                known[name.id] = std::move(name);
            }
            // A container the engines could not name is not asked about again.
            for (const SystemSample::Container& container : containers)
            {
                asked.insert(container.id);
            }
        }
        // Forget containers that are gone.
        std::set<std::string> running;
        for (const SystemSample::Container& container : containers)
        {
            running.insert(container.id);
        }
        std::erase_if(known, [&](const auto& entry) { return !running.count(entry.first); });
        std::erase_if(asked, [&](const std::string& id) { return !running.count(id); });

        for (SystemSample::Container& container : containers)
        {
            if (const auto found = known.find(container.id); found != known.end())
            {
                container.name = found->second.name;
                container.image = found->second.image;
            }
            if (container.name.empty())
            {
                container.name = container.id.substr(0, ShortId);
            }
        }
        return containers;
    }
}
