#pragma once

// Runs the default main context until something async has happened.

#include <glib.h>

#include <functional>

namespace Gibson::TestSupport
{
    // Iterates until `done` holds or `timeoutMs` passes; returns `done()`.
    inline bool RunUntil(const std::function<bool()>& done, int timeoutMs = 3000)
    {
        const gint64 end = g_get_monotonic_time() + static_cast<gint64>(timeoutMs) * 1000;
        while (!done() && g_get_monotonic_time() < end)
        {
            g_main_context_iteration(nullptr, FALSE);
            g_usleep(1000);
        }
        return done();
    }
}
