#pragma once

// Runs the default main context until something async has happened.

#include <glib.h>

#include <gtest/gtest.h>

#include <functional>

namespace Gibson::TestSupport
{
    // How long a test waits for something that must happen (a pairing, a link, a job). Long on purpose:
    // a loaded computer (or an ASAN build) is slow, and a passing test never waits for it.
    constexpr int EventuallyMs = 15000;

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

// Waits (running the main context) until the condition, a lambda or an expression, holds; fails with its text.
//   ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
// A second argument gives another time in milliseconds: ASSERT_EVENTUALLY_FOR(cond, 60000).
#define ASSERT_EVENTUALLY(...) \
    ASSERT_TRUE(::Gibson::TestSupport::RunUntil(__VA_ARGS__, ::Gibson::TestSupport::EventuallyMs)) << "never became true: " #__VA_ARGS__
#define EXPECT_EVENTUALLY(...) \
    EXPECT_TRUE(::Gibson::TestSupport::RunUntil(__VA_ARGS__, ::Gibson::TestSupport::EventuallyMs)) << "never became true: " #__VA_ARGS__
