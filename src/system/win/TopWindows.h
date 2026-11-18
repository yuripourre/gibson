#pragma once

// Every top-level window, with the facts WindowRules decides from. Coordinates
// are physical pixels: the reading thread is per-monitor DPI aware meanwhile,
// whatever the rest of the process is.

#include "WindowRules.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#include <vector>

namespace Gibson
{
    struct TopWindow
    {
        HWND hwnd{};
        // The app's process: a store app's own, not its frame host's. Zero for
        // a store app's frame with no app in it (suspended, or closing).
        DWORD pid{};
        std::string title;
        WindowFacts facts;
    };

    // Top of the z-order first. `facts.onOtherDesktop` is left false: only
    // the virtual desktop manager (COM) can tell.
    std::vector<TopWindow> ReadTopWindows();

    // The primary monitor in physical pixels, to compare frames with.
    Box PrimaryMonitorBox();

    // The full path of a process's program, or empty when it cannot be asked.
    std::string ProcessImagePath(DWORD pid);

    // Makes the calling thread per-monitor DPI aware until it goes.
    class PhysicalPixels
    {
    public:
        PhysicalPixels();
        ~PhysicalPixels();
        PhysicalPixels(const PhysicalPixels&) = delete;
        PhysicalPixels& operator=(const PhysicalPixels&) = delete;

    private:
        DPI_AWARENESS_CONTEXT m_previous{};
    };
}
