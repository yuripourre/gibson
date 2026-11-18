#pragma once

// How often a window's picture is taken where nothing says when it changed
// (Windows: Gibson asks for each picture, where Mutter sends only new ones).
// Quick while the window changes, then slower and slower while it stays the
// same, and never more than a tenth of the time spent capturing.

#include <algorithm>

namespace Gibson
{
    struct CaptureSchedule
    {
        // 5 pictures a second at most, as Mutter's streams are asked for.
        static constexpr int FastestMs = 200;
        static constexpr int SlowestMs = 2000;
        // Waits at least this many times as long as a capture took.
        static constexpr int BusyFactor = 9;

        // The wait after a picture taken `previousMs` after the one before:
        // back to the fastest when it `changed`, else twice as long.
        static int NextDelayMs(int previousMs, bool changed)
        {
            if (changed)
            {
                return FastestMs;
            }
            return std::clamp(previousMs * 2, FastestMs, SlowestMs);
        }

        // `delayMs`, but long enough that capturing (`tookMs` each time) stays a small share.
        static int WithinBudgetMs(int delayMs, int tookMs)
        {
            return std::max(delayMs, tookMs * BusyFactor);
        }
    };
}
