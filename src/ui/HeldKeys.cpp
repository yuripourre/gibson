#include "HeldKeys.h"

namespace Gibson
{
    HeldKeys::Glide HeldKeys::Wanted() const
    {
        auto held = [this](guint key) { return m_held.count(key) ? 1.0f : 0.0f; };
        return {held(GDK_KEY_w) - held(GDK_KEY_s), held(GDK_KEY_d) - held(GDK_KEY_a), held(GDK_KEY_e) - held(GDK_KEY_q),
            held(GDK_KEY_space) - held(GDK_KEY_c), m_held.count(GDK_KEY_Shift_L) > 0 || m_held.count(GDK_KEY_Shift_R) > 0};
    }
}
