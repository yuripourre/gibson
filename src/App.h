#pragma once

#include "Camera.h"
#include "Config.h"
#include "FsService.h"
#include "GlRenderer.h"
#include "Scene.h"
#include "Window.h"

#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    struct Options
    {
        bool windowed{false};
        std::string root;
    };

    // Wires the window, scene, camera, renderer and file service together.
    // Nothing runs while idle: frames are drawn on demand and animations tick
    // only until they settle.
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

    private:
        enum class Mode
        {
            Start,
            Enter,
            Up,
            Refresh,
        };

        struct Folder
        {
            std::string uri;
            std::string name;
        };

        void Show(Mode mode, const std::string& focusUri = {});
        void Enter(int index);
        void Up(int levels = 1);

        void Invalidate();
        void Animate();
        static gboolean OnTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data);
        void Render(int width, int height);

        Mat4 ViewProjection() const;
        Ray RayAt(double x, double y) const;
        void SetHover(int index);
        void ShowCard(int index);
        void CancelCard();

        void OnClick(double x, double y);
        void OnContextMenu(double x, double y);
        bool OnKey(guint keyval, GdkModifierType state);
        void MoveSelection(guint keyval);

        // File actions on an entry (or on the current folder when uri is empty).
        void OpenEntry(const std::string& uri);
        void TrashEntry(const std::string& uri);
        void RenameEntry(const std::string& uri);
        void NewFolder();
        void CopyPath(const std::string& uri);
        void ShowInFiles(const std::string& uri, bool open);
        void Refresh();
        std::string SelectedUri() const;

        bool IsDark() const;
        static void OnColorSchemeChanged(GSettings* settings, const char* key, gpointer data);

        Options m_options;
        Config m_config;
        std::unique_ptr<Window> m_window;
        GlRenderer m_renderer;
        Scene m_scene;
        Camera m_camera;
        FsService m_fs;
        GSettings* m_interfaceSettings{};
        bool m_dark{true};

        std::vector<Folder> m_stack;
        unsigned m_generation{};
        bool m_busy{};
        bool m_realized{};
        bool m_paused{};
        guint m_tick{};
        gint64 m_lastFrameTime{};
        guint m_cardTimer{};
        std::string m_menuUri;
        std::string m_capturePath;
    };
}
