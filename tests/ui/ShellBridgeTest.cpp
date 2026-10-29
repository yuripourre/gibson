#include "ShellBridge.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(WindowsFromReply, ReadsTheShellsList)
    {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a(tssbb)"));
        g_variant_builder_add(&builder, "(tssbb)", static_cast<guint64>(7), "~/git", "org.gnome.Terminal", TRUE, FALSE);
        g_variant_builder_add(&builder, "(tssbb)", static_cast<guint64>(9), "Inbox", "", FALSE, TRUE);
        g_autoptr(GVariant) reply = g_variant_ref_sink(g_variant_new("(a(tssbb))", &builder));
        const auto windows = WindowsFromReply(reply);
        ASSERT_EQ(windows.size(), 2u);
        EXPECT_EQ(windows[0].id, 7u);
        EXPECT_EQ(windows[0].title, "~/git");
        EXPECT_EQ(windows[0].appId, "org.gnome.Terminal");
        EXPECT_TRUE(windows[0].focused);
        EXPECT_FALSE(windows[0].minimized);
        EXPECT_TRUE(windows[1].minimized);
    }

    TEST(WindowsFromReply, IgnoresAnythingElse)
    {
        EXPECT_TRUE(WindowsFromReply(nullptr).empty());
        g_autoptr(GVariant) wrong = g_variant_ref_sink(g_variant_new("(s)", "nope"));
        EXPECT_TRUE(WindowsFromReply(wrong).empty());
    }
}
