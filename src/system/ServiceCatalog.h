#pragma once

// The services Gibson recognises by the port they listen on (Ollama, ...),
// read once from small manifests (data/services/*.ini), so a new one needs
// a file and no code. Immutable once loaded: lookups take no locks.

#include "HostFiles.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct ServiceSpec
    {
        std::string id;
        std::string label;
        std::vector<int> ports;
        // Where its program may be found; a leading ~ is the home folder.
        std::vector<std::string> binaries;
        // A picture: absolute, or relative to the data folders.
        std::string icon;
        // A 3D model (.glb, .gltf, .obj, .stl) stood in the picture's place,
        // which stays the fallback when it cannot be read. Found like `icon`.
        std::string model;
    };

    // The manifest `text`: lines of key=value (id, label, ports, binaries,
    // icon, model; lists comma separated), # for comments. Needs an id and a port.
    std::optional<ServiceSpec> ParseServiceSpec(const std::string& text);

    class ServiceCatalog
    {
    public:
        // Later additions replace earlier ones of the same id.
        void Add(ServiceSpec spec);
        // The service that owns `port`, or null.
        const ServiceSpec* ForPort(int port) const;
        const std::vector<ServiceSpec>& All() const { return m_specs; }
        bool Empty() const { return m_specs.empty(); }
        // The first port of each service whose program is installed, sorted.
        std::vector<int> InstalledPorts(const HostFiles& files) const;

    private:
        void Reindex();

        std::vector<ServiceSpec> m_specs;
        // (port, index into m_specs), sorted by port.
        std::vector<std::pair<int, size_t>> m_byPort;
    };

    // How a service's picture is known to the landscape's icon atlas.
    std::string ServiceIconId(const ServiceSpec& spec);

    // Every *.ini in the folders, in order (later override earlier). Relative
    // icons and models are resolved against the data folders once, here.
    ServiceCatalog LoadServiceCatalog(const std::vector<std::string>& folders, const HostFiles& files);

    // The service folders: system data dirs, then beside the program, then user data, then user config.
    std::vector<std::string> ServiceFolders();
}
