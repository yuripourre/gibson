#include "Menus.h"

#include "FormatNames.h"
#include "Stocks.h"

namespace Gibson
{
    Menu DeviceMenu()
    {
        return {{{"_Check This Device", "check-device"}}};
    }

    Menu FloorMenu(const FloorContext& context)
    {
        if (context.inWorld)
        {
            Menu menu{{{"Add _File…", "add-file"}, {"Add F_older…", "add-folder"}, {"Add _Web Link…", "add-url"}, {"Add _Command…", "add-command"}},
                {{"_Go to Folder…", "go-to"}}, {{"_Refresh", "refresh"}}};
            if (context.canAddComputers)
            {
                menu[0].push_back({"Add Com_puter…", "add-computer"});
            }
            menu[1].push_back({context.figuresRoam ? "Stop Figures Ro_aming" : "Let Figures Ro_am", "toggle-figure-roaming"});
            menu[1].push_back({context.lowPower ? "Leave _Low Power Mode" : "Use _Low Power Mode", "toggle-low-power"});
            if (context.canGoHeadless)
            {
                menu[1].push_back({"Run _Headless Only", "headless-only"});
            }
            menu[1].push_back({context.stocksOn ? "Hide _Stocks" : "Show _Stocks", "toggle-stocks"});
            menu[1].push_back({context.devicesOn ? "Hide Network _Devices" : "Show Network _Devices", "toggle-network-devices"});
            if (context.devicesOn)
            {
                menu[1].push_back({"_Audit Network for Exposure", "audit-network"});
            }
            menu[1].push_back({context.wifiOn ? "Hide W_i-Fi Networks" : "Show W_i-Fi Networks", "toggle-wifi"});
            if (context.canToggleWindows)
            {
                menu[1].push_back({context.windowsShown ? "Hide Window _Pictures" : "Show Window _Pictures", "toggle-window-previews"});
            }
            if (context.canToggleWeb)
            {
                if (context.webOn)
                {
                    menu[1].push_back({"Show Browser Terminals _QR Code…", "show-web-qr"});
                }
                menu[1].push_back({context.webOn ? "Stop Browser _Terminals" : "Allow Browser _Terminals…", "toggle-web-terminals"});
            }
            if (context.canToggleCommands)
            {
                menu[1].push_back({context.commandsOn ? "Stop Remote _Commands" : "Allow Remote _Commands", "toggle-remote-commands"});
            }
            return menu;
        }
        Menu menu{{{"New _Folder…", "new-folder"}, {"Add This Folder to _World", "add-to-world"}},
            {{"_Go to Folder…", "go-to"}, {"Open in _Files", "show-in-files"}, {"_Copy Path", "copy-path"}}, {}};
        if (context.canGoUp)
        {
            menu.back().push_back({"_Up", "up"});
        }
        menu.back().push_back({"_Refresh", "refresh"});
        return menu;
    }

    Menu StockMenu(const std::string& span, const std::string& pace)
    {
        const auto mark = [](bool on, const char* label) { return std::string(on ? "● " : "") + label; };
        Menu menu;
        menu.push_back({{mark(span == StockSpanToken(StockSpan::Day), "1 _day"), StockSpanDayAction},
            {mark(span == StockSpanToken(StockSpan::ThreeDays), "3 _days"), StockSpanThreeDaysAction},
            {mark(span == StockSpanToken(StockSpan::Week), "7 _days"), StockSpanWeekAction}});
        menu.push_back({{mark(pace == StockPaceToken(StockPace::Hour), "Every _hour"), StockPaceHourAction},
            {mark(pace == StockPaceToken(StockPace::Minute), "Every _minute"), StockPaceMinuteAction},
            {mark(pace == StockPaceToken(StockPace::FiveSeconds), "Every 5 _seconds"), StockPaceFiveSecondsAction}});
        menu.push_back({{"_Refresh now", StockRefreshAction}});
        return menu;
    }

    Menu DoorMenu(const DoorContext& context)
    {
        if (context.self)
        {
            return {{{"_Open Shared Folder", "peer-open"}}};
        }
        if (!context.paired)
        {
            if (context.added)
            {
                return {{{"_Pair and Open…", "peer-pair"}}, {{"_Remove Computer", "peer-remove-host"}}};
            }
            return {{{"_Pair and Open…", "peer-pair"}}, {{"_Never Allow This Computer", "peer-block"}}};
        }
        Menu menu;
        if (context.reachable)
        {
            menu.push_back({{"_Open", "peer-open"}, {"Open _Terminal There", "peer-terminal"}, {"_Update Gibson There", "peer-update"}});
            if (context.web)
            {
                menu.back().insert(menu.back().begin() + 2, {"Open Terminals in _Browser", "peer-web"});
            }
            MenuSection prism;
            prism.push_back({"Set _Model on Its Prism…", "peer-cpu-model-set"});
            if (context.prismModel)
            {
                prism.push_back({"P_lain Prism There", "peer-cpu-model-clear"});
            }
            menu.push_back(std::move(prism));
        }
        menu.push_back({context.added ? MenuItem{"_Remove Computer", "peer-remove-host"} : MenuItem{"_Forget This Computer", "peer-forget"}});
        return menu;
    }

    Menu ShowMenu()
    {
        return {{{"_Stop Showing", "show-stop"}}};
    }

    Menu CpuMenu(bool hasModel)
    {
        MenuSection section;
        section.push_back({"Set _Model on the Prism…", "cpu-model-set"});
        if (hasModel)
        {
            section.push_back({"_Plain Prism", "cpu-model-clear"});
        }
        return {section};
    }

    MenuSection RunOnSection(const std::vector<std::string>& computers)
    {
        MenuSection section;
        for (size_t i = 0; i < computers.size(); ++i)
        {
            // An underscore in a label marks a mnemonic; a name's own are doubled.
            std::string name;
            for (const char c : computers[i])
            {
                name += c;
                if (c == '_')
                {
                    name += '_';
                }
            }
            section.push_back({"Run on " + name, "run-on-" + std::to_string(i)});
        }
        return section;
    }

    Menu WorkerMenu(const WorkerContext& context)
    {
        if (context.self)
        {
            Menu menu;
            if (context.busy)
            {
                menu.push_back({{"_Stop the Job", "worker-stop"}});
            }
            return menu;
        }
        if (!context.reachable)
        {
            return {};
        }
        Menu menu{{{"Show the Job's _Log", "worker-log"}}};
        if (context.runsCode)
        {
            menu.push_back({{"_Update Gibson Through This Worker", "worker-update"}});
        }
        menu.push_back({{"Open _Terminal There", "peer-terminal"}});
        return menu;
    }

    Menu RemoteFloorMenu(bool canGoUp)
    {
        MenuSection section;
        if (canGoUp)
        {
            section.push_back({"_Up", "up"});
        }
        section.push_back({"_Refresh", "refresh"});
        return {section};
    }

    Menu RemoteCommandMenu()
    {
        return {{{"_Run Here", "open"}}};
    }

    Menu RemoteEntryMenu(bool directory)
    {
        if (directory)
        {
            return {{{"_Open", "open"}}};
        }
        return {{{"_Open", "open"}, {"Save to My _Public", "save-to-public"}}};
    }

    const std::vector<EntryMenuContributor>& BuiltinEntryMenuContributors()
    {
        static const std::vector<EntryMenuContributor> contributors{
            [](const FormatRegistry& formats, const Entry& entry, Place place, Menu& menu) {
                if (place != Place::World || !formats.ChangeableLook(entry))
                {
                    return;
                }
                MenuSection look{{"Change _Look…", "change-look"}};
                if (!entry.model.empty())
                {
                    look.push_back({"_Default Look", "default-look"});
                }
                menu.insert(menu.begin(), look);
            },
            [](const FormatRegistry& formats, const Entry& entry, Place place, Menu& menu) {
                if (place != Place::World || entry.id.empty() || entry.model.empty() || formats.RoleOf(entry) == Role::Unassigned)
                {
                    return;
                }
                menu.insert(menu.begin(), MenuSection{{"Reassign to _File…", "assign-file"}, {"Reassign to F_older…", "assign-folder"},
                                              {"Reassign to _Web Link…", "assign-url"}, {"Reassign to _Command…", "assign-command"}});
            }};
        return contributors;
    }

    Menu EntryMenu(const FormatRegistry& formats, const Entry& entry, Place place, const std::vector<EntryMenuContributor>& contributors)
    {
        Menu menu = formats.Of(entry).view->ItemMenu(place);
        for (const EntryMenuContributor& contribute : contributors)
        {
            contribute(formats, entry, place, menu);
        }
        return menu;
    }
}
