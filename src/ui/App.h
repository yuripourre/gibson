#pragma once

#include "AppContext.h"
#include "ShellBridge.h"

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
    //
    // and keeps what belongs to the app as a whole: the theme, pausing, and
    // the development hooks.
    class KeyboardInput;
    class PointerInput;

    class App
    {
    public:
        App(GtkApplication* application, Options options);
        ~App();

        void SetPaused(bool paused);
        void Reload();

        // Development hooks (exported only with --windowed).
        void Capture(const std::string& path);
        void SimulateKey(const std::string& name);
        void Hover(int index);
        void Select(int index);
        void Activate(int index);
        void MenuAction(const std::string& action);
        void Spin(double pixels);
        // "url|name|address", "command|name|command line|folder" or "path|uri".
        void AddToWorld(const std::string& spec);

    private:
        bool IsDark() const;
        // Asks the shell for the open windows and shows them on the apps.
        void RefreshWindows();
        static void OnColorSchemeChanged(GSettings* settings, const char* key, gpointer data);

        AppContext m_app;
        std::unique_ptr<FrameLoop> m_frames;
        std::unique_ptr<Highlights> m_highlights;
        std::unique_ptr<Navigator> m_navigator;
        std::unique_ptr<LiveMarks> m_marks;
        std::unique_ptr<FileActions> m_files;
        std::unique_ptr<WorldActions> m_worldActions;
        std::unique_ptr<PointerInput> m_pointer;
        std::unique_ptr<KeyboardInput> m_keyboard;
        GSettings* m_interfaceSettings{};
        WindowWatch m_windows;
    };
}
