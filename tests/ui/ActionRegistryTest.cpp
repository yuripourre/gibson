#include "actions/ActionRegistry.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ActionRegistry, RunsAnActionOnTheUriItIsGiven)
    {
        ActionRegistry actions;
        std::string seen;
        ASSERT_TRUE(actions.Add("open", [&seen](const std::string& uri) { seen = uri; }));
        EXPECT_TRUE(actions.Has("open"));
        EXPECT_TRUE(actions.Run("open", "file:///a"));
        EXPECT_EQ(seen, "file:///a");
    }

    TEST(ActionRegistry, AnUnknownActionDoesNothing)
    {
        const ActionRegistry actions;
        EXPECT_FALSE(actions.Has("nope"));
        EXPECT_FALSE(actions.Run("nope", ""));
    }

    TEST(ActionRegistry, ANameAlreadyTakenIsRefused)
    {
        ActionRegistry actions;
        int calls = 0;
        EXPECT_TRUE(actions.Add("go", [&calls](const std::string&) { calls = 1; }));
        EXPECT_FALSE(actions.Add("go", [&calls](const std::string&) { calls = 2; }));
        EXPECT_FALSE(actions.Add("empty", nullptr));
        actions.Run("go", "");
        EXPECT_EQ(calls, 1);
        EXPECT_EQ(actions.Names(), (std::vector<std::string>{"go"}));
    }
}
