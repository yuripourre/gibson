#include "Menus.h"

#include "Entries.h"

#include <algorithm>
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
        const Entry gateway = MakeEntry("↑ Home", "gateway");
        EXPECT_EQ(Actions(EntryMenu(TestFormats(), gateway, Place::Room)), (std::vector<std::string>{"open"}));
    }

    TEST(EntryMenu, RoomFolderMenu)
    {
        const Entry folder = MakeEntry("Pictures", "folder");
        EXPECT_EQ(EntryMenu(TestFormats(), folder, Place::Room).front()[1].action, "show-in-files");
    }

    TEST(EntryMenu, WorldCommandHasChangeLook)
    {
        const Entry command = MakeEntry("Build", "command");
        const auto actions = Actions(EntryMenu(TestFormats(), command, Place::World));
        EXPECT_NE(std::find(actions.begin(), actions.end(), "change-look"), actions.end());
    }

    TEST(EntryMenu, UnassignedIconCanBeAssigned)
    {
        const Entry icon = MakeEntry("Icon", "unassigned");
        EXPECT_EQ(TestFormats().RoleOf(icon), Role::Unassigned);
        const Menu menu = EntryMenu(TestFormats(), icon, Place::World);
        EXPECT_EQ(menu[1][0].action, "assign-file");
    }
}
