#pragma once

// gibson-headless's command line, as a pure parse.
//
//   gibson-headless [run]            be this computer's Gibson with no screen (the systemd unit runs this)
//   gibson-headless status           who it is, what it allows, who it is paired with
//   gibson-headless pending          pairing requests waiting for an answer
//   gibson-headless accept <code>    pair with the computer that shows <code>
//   gibson-headless decline <code>   turn it down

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
        // Non-empty: the arguments were wrong, and why.
        std::string error;
    };

    HeadlessCommand ParseHeadlessArgs(const std::vector<std::string>& args);
    std::string HeadlessUsage();
}
