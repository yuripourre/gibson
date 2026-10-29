#pragma once

#include "CommandRunner.h"
#include "FsService.h"

#include <string>

namespace Gibson
{
    // The hover card's text for an entry: size and date, an address, a
    // command and how it is doing, where a gateway leads. `command` is the
    // command line of a command object and `state` how it last ran (nullptr
    // if never); `now` is wall-clock seconds.
    std::string DescribeEntry(const Entry& entry, const std::string& command, const CommandState* state, double now);
}
