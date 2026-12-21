#pragma once

// gibson's command line, as a pure parse.
//
//   gibson [run]             be this computer's Gibson, with or without the desktop (gibson.service runs this)
//   gibson status            who it is, what it allows, who it is paired with
//   gibson pair <computer>   log in to a computer with ssh and keep it as paired
//   gibson jobs [--tsv]      the jobs running here and on the paired computers, and those waiting

#include "Control.h"

#include <string>
#include <vector>

namespace Gibson
{
    // The exit codes: as gibson-gen's (sysexits.h).
    constexpr int HeadlessUsageError = 64;
    constexpr int HeadlessUnavailable = 69;
    // Sharing is off in gibson.conf: nothing to do, and no point restarting.
    constexpr int HeadlessConfigError = 78;
    // Another Gibson of this user shares already (the desktop): try again later.
    constexpr int HeadlessTryLater = 75;

    struct HeadlessCommand
    {
        bool run{};
        bool help{};
        // When not running: what to ask the running one.
        ControlRequest request;
        // jobs --tsv: the service's lines as they are, for a program.
        bool tsv{};
        // Non-empty: the arguments were wrong, and why.
        std::string error;
    };

    HeadlessCommand ParseHeadlessArgs(const std::vector<std::string>& args);
    std::string HeadlessUsage();
}
