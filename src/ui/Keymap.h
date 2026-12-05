#pragma once

#include <gdk/gdk.h>

namespace Gibson
{
    enum class KeyCommand
    {
        None,
        // W A S D, Q E, Space C and Shift: held while gliding or walking.
        Move,
        ToggleWalk,
        Up,
        Activate,
        // Remove from the world, or trash in a folder.
        Delete,
        // Edit the object, or rename in a folder.
        Edit,
        Refresh,
        // Stop walking, or clear the selection.
        Escape,
        SelectLeft,
        SelectRight,
        SelectUp,
        SelectDown,
        NewFolder,
        CopyPath,
        GoTo,
        ToggleWindowPreviews,
        // A windowed Gibson fills the screen. Esc leaves it.
        Fullscreen,
    };

    // Keys that glide the camera while held (lowercase keyvals).
    bool IsMovementKey(guint lower);

    // What a key press means, before knowing where we are.
    KeyCommand CommandForKey(guint keyval, GdkModifierType state);
}
