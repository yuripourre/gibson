#pragma once

#include "ProcParsers.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Running Docker and podman containers, from their cgroups: Docker's
    // under system.slice, rootful podman's under machine.slice, rootless
    // podman's under the user's manager (`userManager`, ending in '/').
    // Names come from the engines only when a container not seen before
    // shows up: one query of Docker's socket, or a read of podman's
    // containers.json. Containers they cannot name keep their short id.
    std::vector<SystemSample::Container> ReadContainers(const std::string& userManager);
}
