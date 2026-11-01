#pragma once

// Making sense of cgroup names and of the container engines' answers.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gibson
{
    // A container's cgroup: "docker-<id>.scope" or "libpod-<id>.scope"
    // (not podman's "libpod-conmon-"); the engine and the id.
    std::optional<std::pair<std::string, std::string>> ContainerScope(std::string_view name);

    struct ContainerName
    {
        std::string id;
        std::string name;
        std::string image;
    };
    // Docker's GET /containers/json body: each container's id, name (without
    // the leading slash) and image. Only the fields needed, no JSON parser.
    std::vector<ContainerName> DockerNames(std::string_view json);
    // Podman's containers.json: ids, names, and the image name from the
    // escaped metadata when it is there.
    std::vector<ContainerName> PodmanNames(std::string_view json);

    // What to call the app in a unit of the user's manager:
    // "app-gnome-org.gnome.Software-3110.scope" → "Software",
    // "dbus-:1.2-org.gnome.Shell.CalendarServer@0.service" → "Shell.CalendarServer",
    // "app-gnome\x2dsession\x2dmanager.slice" → "gnome-session-manager".
    std::string AppName(std::string_view unit);

    // The desktop id (without ".desktop") of an app a launcher started:
    // "app-gnome-org.gnome.Software-3110.scope" → "org.gnome.Software",
    // "app-org.gnome.Terminal.slice" → "org.gnome.Terminal". Empty for
    // services, which have no window to bring forward.
    std::string AppDesktopId(std::string_view unit);

    // The unit directly under app.slice or session.slice in a unified cgroup
    // path (`/user.slice/.../app.slice/app-firefox.scope/...`), or empty.
    std::string ParentAppUnit(std::string_view cgroupPath);
}
