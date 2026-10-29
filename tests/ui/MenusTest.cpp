#include "Menus.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::MakeEntry;
    using TestSupport::TestFormats;

    namespace
    {
        std::vector<std::string> Actions(const Menu& menu)
        {
            std::vector<std::string> actions;
            for (const MenuSection& section : menu)
            {
                for (const MenuItem& item : section)
                {
                    actions.push_back(item.action);
                }
            }
            return actions;
        }
    }

    TEST(FloorMenu, TheWorldAddsThings)
    {
        const auto actions = Actions(FloorMenu({true, false, false}));
        EXPECT_EQ(actions, (std::vector<std::string>{"add-file", "add-folder", "add-url", "add-command", "go-to", "walk", "refresh"}));
        EXPECT_EQ(FloorMenu({true, true, false})[1][1].label, "Stop _Walking");
        EXPECT_EQ(FloorMenu({true, false, false})[1][1].label, "_Walk Around");
    }

    TEST(FloorMenu, ARoomActsOnItsFolder)
    {
        const auto top = Actions(FloorMenu({false, false, false}));
        EXPECT_EQ(top, (std::vector<std::string>{"new-folder", "add-to-world", "go-to", "show-in-files", "copy-path", "refresh"}));
        const auto nested = Actions(FloorMenu({false, false, true}));
        EXPECT_EQ(nested[nested.size() - 2], "up");
    }

    TEST(EntryMenu, ComesFromTheEntrysFormat)
    {
        EXPECT_EQ(EntryMenu(TestFormats(), MakeEntry("Build", "command"), Place::World).front().front().label, "_Run");
        EXPECT_EQ(Actions(EntryMenu(TestFormats(), MakeEntry("↑ Home", "gateway"), Place::Room)), (std::vector<std::string>{"open"}));
        EXPECT_EQ(EntryMenu(TestFormats(), MakeEntry("Pictures", "folder"), Place::Room).front()[1].action, "show-in-files");
    }
}
