#pragma once

// The services Gibson recognises by the port they listen on (Ollama, ...),
// or by the process that listens or the user it runs as (Hermes, whose
// ports change),
// read once from small manifests (data/services/*.ini), so a new one needs
// a file and no code. A port can also require the listener's command line
// (ComfyUI, which shares its port with whatever else might take it).
// Immutable once loaded: lookups take no locks.

#include "HostFiles.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct ServiceSpec
    {
        std::string id;
        std::string label;
        std::vector<int> ports;
        // Process names (/proc/pid/comm) whose listening ports are this
        // service's; * and ? match as in a shell ("gibson_*").
        std::vector<std::string> processes;
        // Users whose listening ports are this service's, for processes
        // whose files cannot be read (another user's).
        std::vector<std::string> users;
        // Where its program may be found; a leading ~ is the home folder.
        std::vector<std::string> binaries;
        // Shell patterns (* and ?) for the listener's command (the program,
        // its folder and its arguments). Empty means the port is enough.
        // Compared without regard to case. A listening port counts only when
        // one matches; installed-but-not-running still uses the port alone.
        std::vector<std::string> cmdline;
        // A picture: absolute, or relative to the data folders.
        std::string icon;
        // A 3D model (.glb, .gltf, .obj, .stl) stood in the picture's place,
        // which stays the fallback when it cannot be read. Found like `icon`.
        std::string model;
        // The model walks the scene with the roaming figures, off its plate
        // or its terminal's roof and back (Claude Code).
        bool roams{};
    };

    // The manifest `text`: lines of key=value (id, label, ports, processes,
    // users, binaries, cmdline, icon, model, roams (yes or no); lists comma separated), # for comments.
    // Needs an id and a port, a process or a user.
    std::optional<ServiceSpec> ParseServiceSpec(const std::string& text);

    class ServiceCatalog
    {
    public:
        // Later additions replace earlier ones of the same id.
        void Add(ServiceSpec spec);
        // The service that owns `port`, or null.
        const ServiceSpec* ForPort(int port) const;
        // The service listening on `port`. The one that claims the number,
        // when it names no command line or `command` matches one it names;
        // otherwise the one `process` is, then the one `user` runs.
        const ServiceSpec* ForListener(int port, std::string_view process, std::string_view user, std::string_view command) const;
        // The service that `process` is (the first that names it), or null.
        const ServiceSpec* ForProcess(const std::string& process) const;
        // The service whose processes run as `user`, or null.
        const ServiceSpec* ForUser(const std::string& user) const;
        // The service with this id, or null.
        const ServiceSpec* ForId(const std::string& id) const;
        const std::vector<ServiceSpec>& All() const { return m_specs; }
        bool Empty() const { return m_specs.empty(); }
        // The first port of each service with ports whose program is installed, sorted.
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
