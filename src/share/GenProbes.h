#pragma once

#include "GenSlots.h"

#include <chrono>
#include <functional>
#include <string>

namespace Gibson
{
    // Capabilities a computer finds by looking, so that installing a program is
    // enough to offer it: `blender`, on PATH or in ~/.local/bin. Nothing runs in
    // the background: a question about what is offered (a job, GENSTATUS,
    // GENCAPS) looks again when the last look is older than `maxAge`. What
    // gibson.conf says (`written`) wins over what is found.
    struct GenProbeSettings
    {
        // Where programs are looked for after PATH.
        std::string userBin;
        std::chrono::milliseconds maxAge{std::chrono::seconds(60)};
        // How long a question waits for a look under way before it takes the last one.
        std::chrono::milliseconds wait{std::chrono::seconds(2)};
        // A program asked its version for longer than this is killed.
        std::chrono::milliseconds timeout{std::chrono::seconds(30)};

        static GenProbeSettings Defaults();
    };

    // `written` with what is found added; safe to call from any thread.
    std::function<GenCapabilities()> ProbedGenCapabilities(std::function<GenCapabilities()> written,
        GenProbeSettings settings = GenProbeSettings::Defaults());
}
