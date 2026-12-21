#pragma once

// Where the desktop window goes on Windows: over the desktop icons, under
// every app, on the primary monitor. Plain Win32 so that both Gibson and its
// launcher (gibson-supervisor, which links no GLib) can use it.
//
// Gibson stays a top-level window of its own, kept just above the "icon host",
// the window that holds the desktop icons (SHELLDLL_DefView): Progman, or on
// older Windows a WorkerW split off from it. Owning it to that window or
// making it a child of it would join Gibson's input to Explorer's, so a hang
// in either would freeze the other.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace Gibson
{
    // The top-level window holding the desktop icons, else Progman; null
    // while Explorer is not running.
    HWND FindIconHost();

    // The primary monitor, and the part of it the desktop takes: its work
    // area, so that Explorer never takes Gibson for a fullscreen window and
    // hides the taskbar behind it (one pixel less on an auto-hidden
    // taskbar's edge, for the same reason).
    RECT PrimaryMonitorRect();
    RECT DesktopRect();

    // No caption, borders or buttons; no taskbar button or Alt-Tab entry.
    void StyleAsDesktop(HWND window);
    // The style bits StyleAsDesktop sets and clears, to keep them so.
    LONG_PTR DesktopStyle(LONG_PTR style);
    LONG_PTR DesktopExStyle(LONG_PTR exStyle);

    // Moves `self` to `rect`, directly above `host` in the z-order (at the
    // bottom when there is no host). Never activates it.
    void KeepJustAbove(HWND self, HWND host, const RECT& rect);
}
