#pragma once

// What the context menu offers, as data (Popups shows it).

#include "FormatRegistry.h"

#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // The floor menu's toggles the GNOME extension's top-bar menu offers too (the `toggle` action on D-Bus).
    inline const std::vector<std::string>& TopBarToggles()
    {
        static const std::vector<std::string> names{"toggle-low-power", "toggle-figure-roaming", "toggle-window-previews", "toggle-stocks",
            "toggle-network-devices", "toggle-wifi", "toggle-web-terminals", "toggle-remote-commands"};
        return names;
    }

    // Where a right-click on the bare floor happened.
    struct FloorContext
    {
        // In the world, rather than inside a folder.
        bool inWorld{};
        bool walking{};
        // A room with somewhere to go up to.
        bool canGoUp{};
        // The windows' live pictures can be turned on and off, and whether they are on.
        bool canToggleWindows{};
        bool windowsShown{};
        // Browser terminals can be turned on and off (not on Windows), and whether they are on.
        bool canToggleWeb{};
        bool webOn{};
        // The services and workers wander the scene.
        bool figuresRoam{};
        // Sharing is on, so paired computers can be allowed to run commands here, and whether they are.
        bool canToggleCommands{};
        bool commandsOn{};
        // Low-power mode: slower animation, and no roaming figures or window pictures.
        bool lowPower{};
        // The stock island is showing.
        bool stocksOn{};
        // Sharing is on, so a computer can be added by address (a rented server).
        bool canAddComputers{};
        // The network's devices, and the Wi-Fi networks, are showing.
        bool devicesOn{};
        bool wifiOn{};
        // This is the desktop instance with sharing on, so it can hand the machine to
        // gibson-headless (not a windowed one, and not Windows).
        bool canGoHeadless{};
        // The GNOME extension's top bar holds the toggles (TopBarToggles) and the desktop's own switch
        // (Linux): the floor menu leaves them out. Windows has no top bar, so its floor menu keeps them.
        bool topBar{};
    };

    // The floor's menu: adding things to the world, or acting on the folder.
    Menu FloorMenu(const FloorContext& context);

    // A door to another computer (or this one's own shared folder).
    struct DoorContext
    {
        bool self{};
        bool paired{};
        bool reachable{};
        // It serves browser terminals.
        bool web{};
        // It wears a model on its CPU prism.
        bool prismModel{};
        // It was added by address (Add Computer…): removing it also stops reaching for it.
        bool added{};
        // Its address is known, so the file manager can open it over SFTP (Open in Files).
        bool files{};
        // Its island is locked in place.
        bool locked{};
    };
    // A paired computer in reach can also be given a model for its CPU prism
    // (peer-cpu-model-set; it must allow remote commands), or have it taken off.
    // Any other computer offers a vulnerability scan of the address it was heard
    // at (peer-scan): the same read-only port and exposure checks as a device.
    Menu DoorMenu(const DoorContext& context);

    // The screen on a computer that shows pictures: open a file, and drive the player.
    // Close is there only while this computer is showing something on it.
    Menu ShowMenu(bool showing);

    // This computer's CPU prism: a model to stand on it, or back to a plain one.
    Menu CpuMenu(bool hasModel);

    // The stock island: how far back the candles go, how often they are fetched,
    // and a fetch right now. `span` is "1d", "3d" or "7d"; `pace` is "1h", "1m" or "5s".
    // The current choice is marked.
    Menu StockMenu(const std::string& span, const std::string& pace);
    // A device on the local network (Show Network Devices).
    Menu DeviceMenu();

    // A generation worker's figure, on another computer's island or our own pad.
    struct WorkerContext
    {
        bool self{};
        bool reachable{};
        // It has the job running there now.
        bool busy{};
        // gen-dispatch's built-in worker, which runs code (and so can update Gibson there).
        bool runsCode{};
    };
    // A job the pile lists, so the menu can stop it or take it off the line.
    struct JobMenu
    {
        std::string label;
        // gibson-job:// uri; empty when it cannot be cancelled from here.
        std::string uri;
        bool running{};
    };

    // Empty when it offers nothing (another computer out of reach, our own idle worker
    // with nothing waiting). Another computer's also opens a terminal there
    // (peer-terminal, on the figure's uri). Waiting jobs are taken off the line
    // (job-cancel, on `jobs`' uri); a running job on another computer is stopped
    // the same way when its id is known.
    Menu WorkerMenu(const WorkerContext& context, const std::vector<JobMenu>& jobs = {});

    // "Run on <computer>" for a command, one item per computer (run-on-0, run-on-1...).
    MenuSection RunOnSection(const std::vector<std::string>& computers);

    // A command another computer shows in its room: it can only be run there.
    Menu RemoteCommandMenu();

    // Inside another computer's folder: files can be opened or kept, nothing is changed there.
    // `files` offers Open in Files (the whole computer in the file manager over SFTP).
    Menu RemoteFloorMenu(bool canGoUp, bool files = false);
    Menu RemoteEntryMenu(bool directory);

    // Adds its sections to an entry's menu, after its format's view made it.
    using EntryMenuContributor = std::function<void(const FormatRegistry& formats, const Entry& entry, Place place, Menu& menu)>;

    // The contributors the app ships with (the look items).
    const std::vector<EntryMenuContributor>& BuiltinEntryMenuContributors();

    // An entry's menu: its format's view, then each contributor in order.
    Menu EntryMenu(const FormatRegistry& formats, const Entry& entry, Place place,
        const std::vector<EntryMenuContributor>& contributors = BuiltinEntryMenuContributors());
}
