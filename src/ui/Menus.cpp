#include "Menus.h"

#include "FormatNames.h"
#include "Stocks.h"

#include <string>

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
            // What stays without a top bar: the toggles, and closing the desktop.
            const bool toggles = !context.topBar;
            if (toggles)
            {
                menu[1].push_back({context.figuresRoam ? "Stop Figures Ro_aming" : "Let Figures Ro_am", "toggle-figure-roaming"});
                menu[1].push_back({context.lowPower ? "Leave _Low Power Mode" : "Use _Low Power Mode", "toggle-low-power"});
            }
            if (toggles && context.canGoHeadless)
            {
                menu[1].push_back({"_Close the Desktop", "headless-only"});
            }
            if (toggles)
            {
                menu[1].push_back({context.stocksOn ? "Hide _Stocks" : "Show _Stocks", "toggle-stocks"});
                menu[1].push_back({context.devicesOn ? "Hide Network _Devices" : "Show Network _Devices", "toggle-network-devices"});
            }
            if (context.devicesOn)
            {
                menu[1].push_back({"_Audit Network for Exposure", "audit-network"});
            }
            if (toggles)
            {
                menu[1].push_back({context.wifiOn ? "Hide W_i-Fi Networks" : "Show W_i-Fi Networks", "toggle-wifi"});
            }
            if (toggles && context.canToggleWindows)
            {
                menu[1].push_back({context.windowsShown ? "Hide Window _Pictures" : "Show Window _Pictures", "toggle-window-previews"});
            }
            if (context.canToggleWeb)
            {
                if (context.webOn)
                {
                    menu[1].push_back({"Show Browser Terminals _QR Code…", "show-web-qr"});
                }
                if (toggles)
                {
                    menu[1].push_back({context.webOn ? "Stop Browser _Terminals" : "Allow Browser _Terminals…", "toggle-web-terminals"});
                }
            }
            if (toggles && context.canToggleCommands)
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
        const MenuItem scan{"Scan for _Vulnerabilities", "peer-scan"};
        if (!context.paired)
        {
            const MenuItem dismiss = context.added ? MenuItem{"_Remove Computer", "peer-remove-host"} : MenuItem{"_Never Allow This Computer", "peer-block"};
            return {{{"_Pair and Open…", "peer-pair"}}, {scan}, {dismiss}};
        }
        Menu menu;
        if (context.reachable)
        {
            MenuSection open{{"_Open", "peer-open"}};
#ifndef _WIN32
            if (context.files)
            {
                open.push_back({"Open in _Files", "show-in-files"});
            }
#endif
            open.push_back({"Open _Terminal There", "peer-terminal"});
            if (context.web)
            {
                open.push_back({"Open Terminals in _Browser", "peer-web"});
            }
            open.push_back({"_Update Gibson There", "peer-update"});
            menu.push_back(std::move(open));
            MenuSection prism;
            prism.push_back({"Set _Model on Its Prism…", "peer-cpu-model-set"});
            if (context.prismModel)
            {
                prism.push_back({"P_lain Prism There", "peer-cpu-model-clear"});
            }
            menu.push_back(std::move(prism));
        }
        menu.push_back({{context.locked ? "Un_lock" : "_Lock in Place", "peer-lock"}});
        menu.push_back({scan});
        menu.push_back({context.added ? MenuItem{"_Remove Computer", "peer-remove-host"} : MenuItem{"_Forget This Computer", "peer-forget"}});
        return menu;
    }

    Menu ShowMenu(bool showing)
    {
        Menu menu{{{"Open _File…", "show-open"}}, {{"_Pause", "show-pause"}, {"_Next", "show-next"}, {"_Subtitles", "show-subtitles"}}};
        if (showing)
        {
            menu.push_back({{"_Close", "show-stop"}});
        }
        return menu;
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

    namespace
    {
        // A mnemonic label: "_" in a job's title is not a shortcut.
        std::string Mnemonic(const std::string& text)
        {
            std::string out;
            constexpr size_t Cap = 48;
            for (const char c : text)
            {
                if (out.size() >= Cap)
                {
                    out += "…";
                    break;
                }
                if (c == '_')
                {
                    out += '_';
                }
                out += c;
            }
            return out;
        }

        void AddJobs(Menu& menu, const std::vector<JobMenu>& jobs, bool stopRunning)
        {
            MenuSection stops;
            MenuSection waiting;
            int running = 0;
            for (const JobMenu& job : jobs)
            {
                running += job.running && !job.uri.empty() ? 1 : 0;
            }
            for (const JobMenu& job : jobs)
            {
                if (job.uri.empty())
                {
                    continue;
                }
                if (job.running)
                {
                    if (!stopRunning)
                    {
                        continue;
                    }
                    const std::string label = running > 1 && !job.label.empty() ? "_Stop " + Mnemonic(job.label) : "_Stop the Job";
                    stops.push_back({label, "job-cancel", job.uri});
                }
                else
                {
                    const std::string name = job.label.empty() ? std::string("that job") : Mnemonic(job.label);
                    waiting.push_back({"_Remove " + name, "job-cancel", job.uri});
                }
            }
            if (!stops.empty())
            {
                menu.insert(menu.begin(), std::move(stops));
            }
            if (!waiting.empty())
            {
                menu.push_back(std::move(waiting));
            }
        }
    }

    Menu WorkerMenu(const WorkerContext& context, const std::vector<JobMenu>& jobs)
    {
        if (context.self)
        {
            Menu menu;
            if (context.busy)
            {
                menu.push_back({{"_Stop the Job", "worker-stop"}});
            }
            AddJobs(menu, jobs, false);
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
        AddJobs(menu, jobs, true);
        return menu;
    }

    Menu RemoteFloorMenu(bool canGoUp, bool files)
    {
        MenuSection section;
#ifndef _WIN32
        if (files)
        {
            section.push_back({"Open in _Files", "show-in-files"});
        }
#endif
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
