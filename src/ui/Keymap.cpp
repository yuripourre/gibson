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

    KeyCommand CommandForKey(guint keyval, GdkModifierType state)
    {
        const bool ctrl = state & GDK_CONTROL_MASK;
        const bool shift = state & GDK_SHIFT_MASK;
        const guint lower = gdk_keyval_to_lower(keyval);
        if (!ctrl && !(state & GDK_ALT_MASK) && IsMovementKey(lower))
        {
            return KeyCommand::Move;
        }
        switch (keyval)
        {
            case GDK_KEY_Tab:
                return KeyCommand::ToggleWalk;
            case GDK_KEY_BackSpace:
            case GDK_KEY_Back:
                return KeyCommand::Up;
            case GDK_KEY_Return:
            case GDK_KEY_KP_Enter:
                return KeyCommand::Activate;
            case GDK_KEY_Delete:
                return KeyCommand::Delete;
            case GDK_KEY_F2:
                return KeyCommand::Edit;
            case GDK_KEY_F5:
                return KeyCommand::Refresh;
            case GDK_KEY_Escape:
                return KeyCommand::Escape;
            case GDK_KEY_Left:
                return KeyCommand::SelectLeft;
            case GDK_KEY_Right:
                return KeyCommand::SelectRight;
            case GDK_KEY_Up:
                return KeyCommand::SelectUp;
            case GDK_KEY_Down:
                return KeyCommand::SelectDown;
            default:
                break;
        }
        if (ctrl && shift && lower == GDK_KEY_n)
        {
            return KeyCommand::NewFolder;
        }
        if (ctrl && !shift && lower == GDK_KEY_c)
        {
            return KeyCommand::CopyPath;
        }
        if (ctrl && !shift && lower == GDK_KEY_l)
        {
            return KeyCommand::GoTo;
        }
        return KeyCommand::None;
    }
}
