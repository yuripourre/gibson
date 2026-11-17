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

    TEST(DoorMenu, OffersWhatTheDoorAllows)
    {
        EXPECT_EQ(Actions(DoorMenu({true, true, true})), (std::vector<std::string>{"peer-open"}));
        EXPECT_EQ(Actions(DoorMenu({false, false, true})), (std::vector<std::string>{"peer-pair", "peer-block"}));
        EXPECT_EQ(Actions(DoorMenu({false, true, true})), (std::vector<std::string>{"peer-open", "peer-terminal", "peer-update", "peer-forget"}));
        EXPECT_EQ(Actions(DoorMenu({false, true, false})), (std::vector<std::string>{"peer-forget"}));
    }

    TEST(WorkerMenu, OffersWhatTheWorkerAllows)
    {
        // Ours: only a running job can be stopped.
        EXPECT_EQ(Actions(WorkerMenu({true, true, true, false})), (std::vector<std::string>{"worker-stop"}));
        EXPECT_TRUE(WorkerMenu({true, true, false, true}).empty());
        // Another computer's: its log, and Gibson updated through the run worker.
        EXPECT_EQ(Actions(WorkerMenu({false, true, false, false})), (std::vector<std::string>{"worker-log"}));
        EXPECT_EQ(Actions(WorkerMenu({false, true, true, true})), (std::vector<std::string>{"worker-log", "worker-update"}));
        EXPECT_TRUE(WorkerMenu({false, false, false, true}).empty());
    }

    TEST(RemoteMenus, NothingIsChangedOnTheOtherComputer)
    {
        EXPECT_EQ(Actions(RemoteEntryMenu(false)), (std::vector<std::string>{"open", "save-to-public"}));
        EXPECT_EQ(Actions(RemoteEntryMenu(true)), (std::vector<std::string>{"open"}));
        EXPECT_EQ(Actions(RemoteFloorMenu(true)), (std::vector<std::string>{"up", "refresh"}));
    }

    TEST(FloorMenu, TheWorldAddsThings)
    {
        const auto actions = Actions(FloorMenu({true, false, false}));
        EXPECT_EQ(actions, (std::vector<std::string>{"add-file", "add-folder", "add-url", "add-command", "go-to", "walk", "refresh"}));
        EXPECT_EQ(FloorMenu({true, true, false})[1][1].label, "Stop _Walking");
        EXPECT_EQ(FloorMenu({true, false, false})[1][1].label, "_Walk Around");
    }

    TEST(FloorMenu, TheWorldTogglesWindowPictures)
    {
        EXPECT_EQ(FloorMenu({true, false, false, true, true})[1].back().label, "Hide Window _Pictures");
        EXPECT_EQ(FloorMenu({true, false, false, true, false})[1].back().label, "Show Window _Pictures");
        EXPECT_EQ(FloorMenu({true, false, false, true, true})[1].back().action, "toggle-window-previews");
        // Without the live landscape there is nothing to toggle, and rooms have other things to offer.
        EXPECT_EQ(FloorMenu({true, false, false, false, false})[1].size(), 2u);
        for (const std::string& action : Actions(FloorMenu({false, false, false, true, true})))
        {
            EXPECT_NE(action, "toggle-window-previews");
        }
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

    TEST(EntryMenu, AContributorAddsItsOwnSection)
    {
        const std::vector<EntryMenuContributor> contributors{
            [](const FormatRegistry&, const Entry&, Place, Menu& menu) { menu.push_back({{"Make _Tea", "make-tea"}}); }};
        const Menu menu = EntryMenu(TestFormats(), MakeEntry("a", "document"), Place::World, contributors);
        EXPECT_EQ(menu.back().front().action, "make-tea");
        // Without the built-in contributors there is no look section.
        const auto actions = Actions(menu);
        EXPECT_EQ(std::find(actions.begin(), actions.end(), "change-look"), actions.end());
    }

    TEST(EntryMenu, ModelIconsCanBeReassigned)
    {
        Entry folder = MakeEntry("Docs", "folder");
        folder.id = "1";
        auto actions = Actions(EntryMenu(TestFormats(), folder, Place::World));
        EXPECT_EQ(std::find(actions.begin(), actions.end(), "assign-url"), actions.end());
        folder.model = "key";
        actions = Actions(EntryMenu(TestFormats(), folder, Place::World));
        EXPECT_NE(std::find(actions.begin(), actions.end(), "assign-url"), actions.end());
        Entry icon = MakeEntry("Icon", "unassigned");
        icon.id = "2";
        icon.model = "key";
        const auto iconActions = Actions(EntryMenu(TestFormats(), icon, Place::World));
        EXPECT_EQ(std::count(iconActions.begin(), iconActions.end(), "assign-file"), 1);
    }

    TEST(RunOnSection, OffersOneItemPerComputerEachWithItsOwnAction)
    {
        const MenuSection section = RunOnSection({"Laptop", "my_pc"});
        ASSERT_EQ(section.size(), 2u);
        EXPECT_EQ(section[0].label, "Run on Laptop");
        EXPECT_EQ(section[0].action, "run-on-0");
        EXPECT_EQ(section[1].label, "Run on my__pc");
        EXPECT_EQ(section[1].action, "run-on-1");
        EXPECT_TRUE(RunOnSection({}).empty());
    }

    TEST(RemoteMenus, ACommandOnAnotherComputerCanOnlyBeRun)
    {
        EXPECT_EQ(Actions(RemoteCommandMenu()), (std::vector<std::string>{"open"}));
    }
}
