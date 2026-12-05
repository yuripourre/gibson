#include "Keymap.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        constexpr auto None = static_cast<GdkModifierType>(0);
        constexpr auto Ctrl = GDK_CONTROL_MASK;
        constexpr auto CtrlShift = static_cast<GdkModifierType>(GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    }

    TEST(Keymap, CtrlShiftVTogglesWindowPreviews)
    {
        // Held Shift reports the uppercase keyval.
        EXPECT_EQ(CommandForKey(GDK_KEY_V, CtrlShift), KeyCommand::ToggleWindowPreviews);
        EXPECT_EQ(CommandForKey(GDK_KEY_v, Ctrl), KeyCommand::None);
        EXPECT_EQ(CommandForKey(GDK_KEY_v, None), KeyCommand::None);
    }

    TEST(Keymap, MovementKeysGlide)
    {
        EXPECT_EQ(CommandForKey(GDK_KEY_w, None), KeyCommand::Move);
        // Held Shift reports the uppercase keyval.
        EXPECT_EQ(CommandForKey(GDK_KEY_W, GDK_SHIFT_MASK), KeyCommand::Move);
        EXPECT_EQ(CommandForKey(GDK_KEY_space, None), KeyCommand::Move);
        EXPECT_EQ(CommandForKey(GDK_KEY_Shift_L, None), KeyCommand::Move);
        // With Ctrl or Alt they are shortcuts, not movement.
        EXPECT_EQ(CommandForKey(GDK_KEY_c, Ctrl), KeyCommand::CopyPath);
        EXPECT_EQ(CommandForKey(GDK_KEY_w, GDK_ALT_MASK), KeyCommand::None);
    }

    TEST(Keymap, NamedKeys)
    {
        EXPECT_EQ(CommandForKey(GDK_KEY_Tab, None), KeyCommand::ToggleWalk);
        EXPECT_EQ(CommandForKey(GDK_KEY_BackSpace, None), KeyCommand::Up);
        EXPECT_EQ(CommandForKey(GDK_KEY_Back, None), KeyCommand::Up);
        EXPECT_EQ(CommandForKey(GDK_KEY_Return, None), KeyCommand::Activate);
        EXPECT_EQ(CommandForKey(GDK_KEY_KP_Enter, None), KeyCommand::Activate);
        EXPECT_EQ(CommandForKey(GDK_KEY_Return, GDK_ALT_MASK), KeyCommand::Fullscreen);
        EXPECT_EQ(CommandForKey(GDK_KEY_KP_Enter, GDK_ALT_MASK), KeyCommand::Fullscreen);
        EXPECT_EQ(CommandForKey(GDK_KEY_Return, static_cast<GdkModifierType>(GDK_ALT_MASK | GDK_SHIFT_MASK)), KeyCommand::Activate);
        EXPECT_EQ(CommandForKey(GDK_KEY_Delete, None), KeyCommand::Delete);
        EXPECT_EQ(CommandForKey(GDK_KEY_F2, None), KeyCommand::Edit);
        EXPECT_EQ(CommandForKey(GDK_KEY_F5, None), KeyCommand::Refresh);
        EXPECT_EQ(CommandForKey(GDK_KEY_Escape, None), KeyCommand::Escape);
        EXPECT_EQ(CommandForKey(GDK_KEY_Left, None), KeyCommand::SelectLeft);
        EXPECT_EQ(CommandForKey(GDK_KEY_Down, None), KeyCommand::SelectDown);
    }

    TEST(Keymap, Shortcuts)
    {
        EXPECT_EQ(CommandForKey(GDK_KEY_N, CtrlShift), KeyCommand::NewFolder);
        EXPECT_EQ(CommandForKey(GDK_KEY_l, Ctrl), KeyCommand::GoTo);
        EXPECT_EQ(CommandForKey(GDK_KEY_L, CtrlShift), KeyCommand::None);
        EXPECT_EQ(CommandForKey(GDK_KEY_n, Ctrl), KeyCommand::None);
        EXPECT_EQ(CommandForKey(GDK_KEY_z, None), KeyCommand::None);
    }
}
