#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"
#include "PauseControl.h"
#include "ShellBridge.h"
#include "ThemeWatch.h"
#include "WindowPreviews.h"

#include <gtk/gtk.h>

#include <memory>
#include <string>

namespace Gibson
{
    // Makes the window and the parts of the app and wires them together:
    //
    //   FrameLoop     frames and time
    //   Highlights    hover, selection and the hover card
    //   Navigator     the world, rooms, and getting between them
    //   LiveMarks     the landscape's view of the world, and running commands
    //   FileActions   opening things, and files in rooms
    //   WorldActions  building the world
    //   PointerInput  hovering, clicks, menus, drags and drops
    //   KeyboardInput key commands and held movement keys
    //   Sharing       the other computers: doors, pairing, remote rooms
    //
    // and what belongs to the app as a whole: the ThemeWatch, the
    // PauseControl, the ActionRegistry, and the development hooks.
    class KeyboardInput;
    class PointerInput;
    class CpuModelActions;
    class Sharing;
    class StocksFeed;
    class NetworkDevicesFeed;
    class WifiFeed;
    class WebTerminals;

    class App
    {
    public:
        App(GtkApplication* application, Options options);
        ~App();

        void SetPaused(bool paused);
        void Reload();
        // One of the floor menu's toggles (TopBarToggles), as the GNOME top bar asks for it; false for any other name.
        bool Toggle(const std::string& action);

        // Development hooks (exported only with --windowed).
        void Capture(const std::string& path);
        void SimulateKey(const std::string& name);
        void Hover(int index);
        void Select(int index);
        void Activate(int index);
        // Double-clicks the door with this uri (gibson://<fingerprint>).
        void OpenDoor(const std::string& uri);
        void MenuAction(const std::string& action);
        void Spin(double pixels);
        // "alpha,beta,radius[,x,y,z]": places the camera there at once, looking
        // at x,y,z (this computer's station when left out).
        void View(const std::string& pose);
        // Shows the dark or the light theme, whatever the desktop prefers
        // (until the desktop's preference changes).
        void ShowTheme(bool dark) { OnThemeChanged(dark); }
        // "url|name|address", "command|name|command line|folder" or "path|uri".
        void AddToWorld(const std::string& spec);

    private:
        void OnThemeChanged(bool dark);
        // Confirmed from the floor: hand this desktop to gibson-headless and quit,
        // once the extension has agreed not to bring the window back.
        void GoHeadless();
        // Asks the shell for the open windows and shows them on the apps.
        void RefreshWindows();
        void OnResumed();

        AppContext m_app;
        // Every menu action, from the parts below. Outlives the window's action group.
        ActionRegistry m_actions;
        std::unique_ptr<FrameLoop> m_frames;
        std::unique_ptr<Highlights> m_highlights;
        std::unique_ptr<Navigator> m_navigator;
        std::unique_ptr<LiveMarks> m_marks;
        std::unique_ptr<FileActions> m_files;
        std::unique_ptr<WorldActions> m_worldActions;
        std::unique_ptr<PointerInput> m_pointer;
        std::unique_ptr<KeyboardInput> m_keyboard;
        ThemeWatch m_theme;
        PauseControl m_pause;
        // The model on the CPU prism; sharing's callbacks reach it, so it is above.
        std::unique_ptr<CpuModelActions> m_cpuModel;
        // Last, so that it goes first: its callbacks reach the parts above.
        std::unique_ptr<Sharing> m_sharing;
        std::unique_ptr<WebTerminals> m_web;
        WindowWatch m_windows;
        // Its frames reach the window and the renderer, which outlive it.
        std::unique_ptr<WindowPreviews> m_previews;
        // Destroyed while the landscape and the frame loop still exist.
        std::unique_ptr<StocksFeed> m_stocks;
        std::unique_ptr<NetworkDevicesFeed> m_devices;
        std::unique_ptr<WifiFeed> m_wifi;
    };
}
