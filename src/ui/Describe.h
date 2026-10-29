#pragma once

#include "CommandRunner.h"
#include "FormatRegistry.h"

#include <string>

namespace Gibson
{
    // How a command's last run is going ("Running for 3m · 1.2 GB · …",
    // "Exited with 1, 5m ago"), or empty when it never ran. `now` is
    // wall-clock seconds.
    std::string CommandStatus(const CommandState* state, double now);

    // The hover card's text for an entry, from its format's view. `command`
    // is the command line of a command object and `state` how it last ran
    // (nullptr if never); `now` is wall-clock seconds.
    std::string DescribeEntry(const FormatRegistry& formats, const Entry& entry, const std::string& command, const CommandState* state,
        double now);
}
