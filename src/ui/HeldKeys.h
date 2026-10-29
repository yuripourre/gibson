#pragma once

#include <gtk/gtk.h>

#include <set>

namespace Gibson
{
    // Which movement keys are down, and the glide they ask for.
    class HeldKeys
    {
    public:
        struct Glide
        {
            // Each -1..1.
            float forward{}, strafe{}, turn{}, rise{};
            bool fast{};
            bool Moving() const { return forward != 0 || strafe != 0 || turn != 0 || rise != 0; }
        };

        // Case does not matter; returns whether anything changed.
        bool Press(guint keyval) { return m_held.insert(gdk_keyval_to_lower(keyval)).second; }
        bool Release(guint keyval) { return m_held.erase(gdk_keyval_to_lower(keyval)) > 0; }
        void Clear() { m_held.clear(); }

        // W/S forward and back, D/A strafe, E/Q turn, Space/C rise and sink,
        // Shift faster.
        Glide Wanted() const;

    private:
        std::set<guint> m_held;
    };
}
