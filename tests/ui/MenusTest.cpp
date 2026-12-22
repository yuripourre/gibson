#include "ContextMenu.h"
#include "Menus.h"
#include "Stocks.h"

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
        EXPECT_EQ(Actions(DoorMenu({false, false, true})), (std::vector<std::string>{"peer-pair", "peer-scan", "peer-block"}));
        EXPECT_EQ(Actions(DoorMenu({false, true, true})),
            (std::vector<std::string>{"peer-open", "peer-terminal", "peer-update", "peer-cpu-model-set", "peer-lock", "peer-scan", "peer-forget"}));
        EXPECT_EQ(Actions(DoorMenu({false, true, false})), (std::vector<std::string>{"peer-lock", "peer-scan", "peer-forget"}));
        // A computer that serves browser terminals offers to open them.
        EXPECT_EQ(Actions(DoorMenu({false, true, true, true})),
            (std::vector<std::string>{"peer-open", "peer-terminal", "peer-web", "peer-update", "peer-cpu-model-set", "peer-lock", "peer-scan", "peer-forget"}));
        // One wearing a model on its prism can have it taken off.
        EXPECT_EQ(Actions(DoorMenu({false, true, true, false, true})),
            (std::vector<std::string>{"peer-open", "peer-terminal", "peer-update", "peer-cpu-model-set", "peer-cpu-model-clear", "peer-lock", "peer-scan", "peer-forget"}));
#ifndef _WIN32
        // A reachable paired computer with an address opens in the file manager.
        EXPECT_EQ(Actions(DoorMenu({false, true, true, false, false, false, true})),
            (std::vector<std::string>{"peer-open", "show-in-files", "peer-terminal", "peer-update", "peer-cpu-model-set", "peer-lock", "peer-scan", "peer-forget"}));
#endif
        // This computer's door stays its shared folder only; an unreachable one offers nothing of the kind.
        const auto selfDoor = Actions(DoorMenu({true, true, true, false, false, false, true}));
        const auto awayDoor = Actions(DoorMenu({false, true, false, false, false, false, true}));
        EXPECT_EQ(std::count(selfDoor.begin(), selfDoor.end(), "show-in-files"), 0);
        EXPECT_EQ(std::count(awayDoor.begin(), awayDoor.end(), "show-in-files"), 0);
    }

    TEST(DoorMenu, AComputerAddedByAddressIsRemovedRatherThanForgotten)
    {
        EXPECT_EQ(Actions(DoorMenu({false, false, true, false, false, true})), (std::vector<std::string>{"peer-pair", "peer-scan", "peer-remove-host"}));
        EXPECT_EQ(Actions(DoorMenu({false, true, false, false, false, true})), (std::vector<std::string>{"peer-lock", "peer-scan", "peer-remove-host"}));
    }

    TEST(FloorMenu, ComputersAreAddedOnlyWithSharing)
    {
        FloorContext context{true, false, false};
        auto actions = Actions(FloorMenu(context));
        context.canAddComputers = true;
        actions = Actions(FloorMenu(context));
        EXPECT_EQ(std::count(actions.begin(), actions.end(), "add-computer"), 1);
    }

    TEST(CpuMenu, SetsAModelAndGoesBackToPlain)
    {
        EXPECT_EQ(Actions(CpuMenu(false)), (std::vector<std::string>{"cpu-model-set"}));
        EXPECT_EQ(Actions(CpuMenu(true)), (std::vector<std::string>{"cpu-model-set", "cpu-model-clear"}));
    }

    TEST(WorkerMenu, OffersWhatTheWorkerAllows)
    {
        // Ours: only a running job can be stopped.
        EXPECT_EQ(Actions(WorkerMenu({true, true, true, false})), (std::vector<std::string>{"worker-stop"}));
        EXPECT_TRUE(WorkerMenu({true, true, false, true}).empty());
        // Another computer's: its log, Gibson updated through the run worker, and a terminal there.
        EXPECT_EQ(Actions(WorkerMenu({false, true, false, false})), (std::vector<std::string>{"worker-log", "peer-terminal"}));
        EXPECT_EQ(Actions(WorkerMenu({false, true, true, true})), (std::vector<std::string>{"worker-log", "worker-update", "peer-terminal"}));
        EXPECT_TRUE(WorkerMenu({false, false, false, true}).empty());
        // Waiting jobs come off the line; a running one on another computer can be stopped.
        const std::vector<JobMenu> jobs{{"bake", "gibson-job://aa/bbbbbbbb", false}, {"train", "gibson-job://aa/cccccccc", true}};
        EXPECT_EQ(Actions(WorkerMenu({true, true, true, false}, jobs)), (std::vector<std::string>{"worker-stop", "job-cancel"}));
        const Menu remote = WorkerMenu({false, true, true, true}, jobs);
        EXPECT_EQ(Actions(remote), (std::vector<std::string>{"job-cancel", "worker-log", "worker-update", "peer-terminal", "job-cancel"}));
        EXPECT_EQ(remote.front().front().uri, "gibson-job://aa/cccccccc");
        EXPECT_EQ(remote.back().front().label, "_Remove bake");
        EXPECT_EQ(remote.back().front().uri, "gibson-job://aa/bbbbbbbb");
    }

    TEST(RemoteMenus, NothingIsChangedOnTheOtherComputer)
    {
        EXPECT_EQ(Actions(RemoteEntryMenu(false)), (std::vector<std::string>{"open", "save-to-public"}));
        EXPECT_EQ(Actions(RemoteEntryMenu(true)), (std::vector<std::string>{"open"}));
        EXPECT_EQ(Actions(RemoteFloorMenu(true)), (std::vector<std::string>{"up", "refresh"}));
#ifndef _WIN32
        EXPECT_EQ(Actions(RemoteFloorMenu(true, true)), (std::vector<std::string>{"show-in-files", "up", "refresh"}));
#endif
    }

    TEST(FloorMenu, RemoteCommandsToggleOnlyWithSharing)
    {
        auto has = [](const Menu& menu, const std::string& label) {
            for (const auto& section : menu)
            {
                for (const auto& item : section)
                {
                    if (item.action == "toggle-remote-commands" && item.label == label)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        FloorContext context{true, false, false};
        EXPECT_FALSE(has(FloorMenu(context), "Allow Remote _Commands"));
        context.canToggleCommands = true;
        EXPECT_TRUE(has(FloorMenu(context), "Allow Remote _Commands"));
        context.commandsOn = true;
        EXPECT_TRUE(has(FloorMenu(context), "Stop Remote _Commands"));
    }

    TEST(FloorMenu, WithATopBarTheTogglesAreLeftToIt)
    {
        FloorContext context{true, false, false};
        context.canToggleWindows = context.canToggleWeb = context.canToggleCommands = context.canGoHeadless = true;
        context.webOn = context.devicesOn = true;
        context.topBar = true;
        const std::vector<std::string> actions = Actions(FloorMenu(context));
        for (const std::string& toggle : TopBarToggles())
        {
            EXPECT_EQ(std::count(actions.begin(), actions.end(), toggle), 0) << toggle;
        }
        EXPECT_EQ(std::count(actions.begin(), actions.end(), "headless-only"), 0);
        // What is no toggle stays.
        EXPECT_EQ(std::count(actions.begin(), actions.end(), "show-web-qr"), 1);
        EXPECT_EQ(std::count(actions.begin(), actions.end(), "audit-network"), 1);
        // Without one (Windows), every toggle is on the floor.
        context.topBar = false;
        const std::vector<std::string> all = Actions(FloorMenu(context));
        for (const std::string& toggle : TopBarToggles())
        {
            EXPECT_EQ(std::count(all.begin(), all.end(), toggle), 1) << toggle;
        }
    }

    TEST(FloorMenu, OffersHeadlessOnlyOnTheDesktop)
    {
        FloorContext absent{true, false, false};
        for (const std::string& action : Actions(FloorMenu(absent)))
        {
            EXPECT_NE(action, "headless-only");
        }
        FloorContext context{true, false, false};
        context.canGoHeadless = true;
        bool found = false;
        for (const auto& section : FloorMenu(context))
        {
            for (const auto& item : section)
            {
                if (item.action == "headless-only")
                {
                    EXPECT_EQ(item.label, "_Close the Desktop");
                    found = true;
                }
            }
        }
        EXPECT_TRUE(found);
        // A room has no such handover, even when the desktop could.
        FloorContext room{false, false, false};
        room.canGoHeadless = true;
        for (const std::string& action : Actions(FloorMenu(room)))
        {
            EXPECT_NE(action, "headless-only");
        }
    }

    TEST(FloorMenu, TheWorldTogglesLowPower)
    {
        auto label = [](bool on) {
            FloorContext context{true, false, false};
            context.lowPower = on;
            for (const auto& section : FloorMenu(context))
            {
                for (const auto& item : section)
                {
                    if (item.action == "toggle-low-power")
                    {
                        return item.label;
                    }
                }
            }
            return std::string();
        };
        EXPECT_EQ(label(false), "Use _Low Power Mode");
        EXPECT_EQ(label(true), "Leave _Low Power Mode");
    }

    TEST(FloorMenu, TheWorldAddsThings)
    {
        const auto actions = Actions(FloorMenu({true, false, false}));
        EXPECT_EQ(actions, (std::vector<std::string>{"add-file", "add-folder", "add-url", "add-command", "go-to", "toggle-figure-roaming", "toggle-low-power",
            "toggle-stocks", "toggle-network-devices", "toggle-wifi", "refresh"}));
    }

    TEST(FloorMenu, TheWorldTogglesFiguresRoaming)
    {
        const auto roaming = [](bool on) { return FloorMenu({true, false, false, false, false, false, false, on})[1][1]; };
        EXPECT_EQ(roaming(true).label, "Stop Figures Ro_aming");
        EXPECT_EQ(roaming(false).label, "Let Figures Ro_am");
        EXPECT_EQ(roaming(true).action, "toggle-figure-roaming");
        // A room has no figures.
        for (const std::string& action : Actions(FloorMenu({false, false, false})))
        {
            EXPECT_NE(action, "toggle-figure-roaming");
        }
    }

    TEST(FloorMenu, TheWorldTogglesWindowPictures)
    {
        EXPECT_EQ(FloorMenu({true, false, false, true, true})[1].back().label, "Hide Window _Pictures");
        EXPECT_EQ(FloorMenu({true, false, false, true, false})[1].back().label, "Show Window _Pictures");
        EXPECT_EQ(FloorMenu({true, false, false, true, true})[1].back().action, "toggle-window-previews");
        // Without the live landscape there is nothing to toggle, and rooms have other things to offer.
        EXPECT_EQ(FloorMenu({true, false, false, false, false})[1].size(), 6u);
        for (const std::string& action : Actions(FloorMenu({false, false, false, true, true})))
        {
            EXPECT_NE(action, "toggle-window-previews");
        }
    }

    TEST(FloorMenu, TheWorldTogglesBrowserTerminals)
    {
        EXPECT_EQ(FloorMenu({true, false, false, false, false, true, false})[1].back().label, "Allow Browser _Terminals…");
        EXPECT_EQ(FloorMenu({true, false, false, false, false, true, true})[1].back().label, "Stop Browser _Terminals");
        EXPECT_EQ(FloorMenu({true, false, false, false, false, true, true})[1].back().action, "toggle-web-terminals");
        EXPECT_EQ(FloorMenu({true, false, false, false, false, true, true})[1][FloorMenu({true, false, false, false, false, true, true})[1].size() - 2].action,
            "show-web-qr");
        // Without tmux (or on Windows) there is no item.
        for (const std::string& action : Actions(FloorMenu({true, false, false, true, true, false, false})))
        {
            EXPECT_NE(action, "toggle-web-terminals");
        }
    }

    TEST(FloorMenu, OffersTheNetworkAuditOnlyWithDevicesOn)
    {
        auto has = [](bool devicesOn) {
            FloorContext context{true, false, false};
            context.devicesOn = devicesOn;
            for (const std::string& action : Actions(FloorMenu(context)))
            {
                if (action == "audit-network")
                {
                    return true;
                }
            }
            return false;
        };
        EXPECT_TRUE(has(true));
        EXPECT_FALSE(has(false));
    }

    TEST(DeviceMenu, OffersTheCheck)
    {
        EXPECT_EQ(Actions(DeviceMenu()), std::vector<std::string>{"check-device"});
        EXPECT_EQ(DeviceMenu()[0][0].label, "_Check This Device");
    }

    TEST(FloorMenu, TheWorldTogglesTheNetworkDevicesAndWifi)
    {
        auto label = [](const std::string& action, bool on) {
            FloorContext context{true, false, false};
            context.devicesOn = on;
            context.wifiOn = on;
            for (const auto& section : FloorMenu(context))
            {
                for (const auto& entry : section)
                {
                    if (entry.action == action)
                    {
                        return entry.label;
                    }
                }
            }
            return std::string();
        };
        EXPECT_EQ(label("toggle-network-devices", false), "Show Network _Devices");
        EXPECT_EQ(label("toggle-network-devices", true), "Hide Network _Devices");
        EXPECT_EQ(label("toggle-wifi", false), "Show W_i-Fi Networks");
        EXPECT_EQ(label("toggle-wifi", true), "Hide W_i-Fi Networks");
        // Not inside a folder.
        for (const std::string& action : Actions(FloorMenu({false, false, false})))
        {
            EXPECT_NE(action, "toggle-wifi");
            EXPECT_NE(action, "toggle-network-devices");
        }
    }

    TEST(FloorMenu, TheWorldTogglesTheStockChart)
    {
        auto item = [](bool on) {
            FloorContext context{true, false, false};
            context.stocksOn = on;
            for (const auto& section : FloorMenu(context))
            {
                for (const auto& entry : section)
                {
                    if (entry.action == "toggle-stocks")
                    {
                        return entry;
                    }
                }
            }
            return MenuItem{};
        };
        EXPECT_EQ(item(false).label, "Show _Stocks");
        EXPECT_EQ(item(false).action, "toggle-stocks");
        EXPECT_EQ(item(true).label, "Hide _Stocks");
        for (const std::string& action : Actions(FloorMenu({false, false, false})))
        {
            EXPECT_NE(action, "toggle-stocks");
        }
    }

    TEST(StockMenu, OffersTheRangeThePaceAndARefresh)
    {
        const Menu menu = StockMenu("3d", "5s");
        ASSERT_EQ(menu.size(), 3u);
        EXPECT_EQ(menu[0][0].label, "1 _day");
        EXPECT_EQ(menu[0][0].action, StockSpanDayAction);
        EXPECT_EQ(menu[0][1].label, "● 3 _days");
        EXPECT_EQ(menu[0][1].action, StockSpanThreeDaysAction);
        EXPECT_EQ(menu[0][2].action, StockSpanWeekAction);
        EXPECT_EQ(menu[1][0].label, "Every _hour");
        EXPECT_EQ(menu[1][0].action, StockPaceHourAction);
        EXPECT_EQ(menu[1][2].label, "● Every 5 _seconds");
        EXPECT_EQ(menu[1][2].action, StockPaceFiveSecondsAction);
        EXPECT_EQ(menu[2][0].label, "_Refresh now");
        EXPECT_EQ(menu[2][0].action, StockRefreshAction);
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
        // Added one by one: GCC 16 takes a lambda copied out of an initializer list for uninitialized.
        std::vector<EntryMenuContributor> contributors;
        contributors.emplace_back([](const FormatRegistry&, const Entry&, Place, Menu& menu) { menu.push_back({{"Make _Tea", "make-tea"}}); });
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

    TEST(ContextMenu, OpensAtThePointerAndStaysOnScreen)
    {
        EXPECT_EQ(MenuOriginAt(100, 80, 40, 20, 800, 600), (MenuOrigin{100, 80}));
        EXPECT_EQ(MenuOriginAt(0, 0, 30, 30, 800, 600), (MenuOrigin{0, 0}));
        // Near the right edge the menu flips to the pointer's left, not the corner.
        const MenuOrigin right = MenuOriginAt(780, 80, 50, 20, 800, 600);
        EXPECT_EQ(right, (MenuOrigin{730, 80}));
        // Near the bottom it flips above the pointer.
        const MenuOrigin bottom = MenuOriginAt(120, 580, 40, 40, 800, 600);
        EXPECT_EQ(bottom, (MenuOrigin{120, 540}));
        // A menu bigger than the overlay is pinned to the origin.
        EXPECT_EQ(MenuOriginAt(400, 300, 900, 700, 800, 600), (MenuOrigin{0, 0}));
    }

    TEST(RemoteMenus, ACommandOnAnotherComputerCanOnlyBeRun)
    {
        EXPECT_EQ(Actions(RemoteCommandMenu()), (std::vector<std::string>{"open"}));
    }

    TEST(ShowMenu, ClosesOnlyWhileSomethingIsShowing)
    {
        const std::vector<std::string> controls = {"show-open", "show-pause", "show-next", "show-subtitles"};
        EXPECT_EQ(Actions(ShowMenu(false)), controls);
        std::vector<std::string> showing = controls;
        showing.push_back("show-stop");
        EXPECT_EQ(Actions(ShowMenu(true)), showing);
    }
}
