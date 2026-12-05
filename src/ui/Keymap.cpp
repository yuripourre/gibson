#include "Keymap.h"

namespace Gibson
{
    bool IsMovementKey(guint lower)
    {
        switch (lower)
        {
            case GDK_KEY_w:
            case GDK_KEY_a:
            case GDK_KEY_s:
            case GDK_KEY_d:
            case GDK_KEY_q:
            case GDK_KEY_e:
            case GDK_KEY_space:
            case GDK_KEY_c:
            case GDK_KEY_Shift_L:
            case GDK_KEY_Shift_R:
                return true;
            default:
                return false;
        }
    }

    namespace
    {
        // Which modifiers a binding needs.
        enum class Chord
        {
            // Named keys: whatever is held.
            Any,
            // Ctrl alone.
            Ctrl,
            // Ctrl and Shift.
            CtrlShift,
            // Alt alone.
            Alt,
        };

        struct KeyBinding
        {
            // Compared lowercase.
            guint key;
            Chord chord;
            KeyCommand command;
        };

        // Add a line here to bind a key.
        constexpr KeyBinding Bindings[] = {
            {GDK_KEY_Tab, Chord::Any, KeyCommand::ToggleWalk},
            {GDK_KEY_BackSpace, Chord::Any, KeyCommand::Up},
            {GDK_KEY_Back, Chord::Any, KeyCommand::Up},
            // Above plain Enter: Any matches every modifier, and the first line wins.
            {GDK_KEY_Return, Chord::Alt, KeyCommand::Fullscreen},
            {GDK_KEY_KP_Enter, Chord::Alt, KeyCommand::Fullscreen},
            {GDK_KEY_Return, Chord::Any, KeyCommand::Activate},
            {GDK_KEY_KP_Enter, Chord::Any, KeyCommand::Activate},
            {GDK_KEY_Delete, Chord::Any, KeyCommand::Delete},
            {GDK_KEY_F2, Chord::Any, KeyCommand::Edit},
            {GDK_KEY_F5, Chord::Any, KeyCommand::Refresh},
            {GDK_KEY_Escape, Chord::Any, KeyCommand::Escape},
            {GDK_KEY_Left, Chord::Any, KeyCommand::SelectLeft},
            {GDK_KEY_Right, Chord::Any, KeyCommand::SelectRight},
            {GDK_KEY_Up, Chord::Any, KeyCommand::SelectUp},
            {GDK_KEY_Down, Chord::Any, KeyCommand::SelectDown},
            {GDK_KEY_n, Chord::CtrlShift, KeyCommand::NewFolder},
            {GDK_KEY_c, Chord::Ctrl, KeyCommand::CopyPath},
            {GDK_KEY_l, Chord::Ctrl, KeyCommand::GoTo},
            {GDK_KEY_v, Chord::CtrlShift, KeyCommand::ToggleWindowPreviews},
        };

        bool Matches(Chord chord, bool ctrl, bool shift, bool alt)
        {
            switch (chord)
            {
                case Chord::Any:
                    return true;
                case Chord::Ctrl:
                    return ctrl && !shift;
                case Chord::CtrlShift:
                    return ctrl && shift;
                case Chord::Alt:
                    return alt && !ctrl && !shift;
            }
            return false;
        }
    }

    KeyCommand CommandForKey(guint keyval, GdkModifierType state)
    {
        const bool ctrl = state & GDK_CONTROL_MASK;
        const bool shift = state & GDK_SHIFT_MASK;
        const bool alt = state & GDK_ALT_MASK;
        const guint lower = gdk_keyval_to_lower(keyval);
        if (!ctrl && !alt && IsMovementKey(lower))
        {
            return KeyCommand::Move;
        }
        for (const KeyBinding& binding : Bindings)
        {
            if (binding.key == lower && Matches(binding.chord, ctrl, shift, alt))
            {
                return binding.command;
            }
        }
        return KeyCommand::None;
    }
}
