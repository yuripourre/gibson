#pragma once

#include "Camera.h"
#include "CommandRunner.h"
#include "Config.h"
#include "FsService.h"
#include "GlRenderer.h"
#include "Landscape.h"
#include "Navigation.h"
#include "ScreenMath.h"
#include "Scene.h"
#include "SystemMonitor.h"
#include "Window.h"
#include "World.h"

#include <gtk/gtk.h>

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    struct Options
    {
        bool windowed{false};
        std::string root;
    };

    // Wires the window, scene, camera, renderer and services together. The
    // bottom of the folder stack is the world (placed objects); folders
    // opened from it are rooms laid out as a grid. Nothing runs while idle:
    // frames are drawn on demand and animations tick only until they settle.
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
        enum class Mode
        {
            Start,
            Enter,
            Up,
            Refresh,
        };

        bool InWorld() const { return m_stack.size() == 1; }
        void Show(Mode mode, const std::string& focusUri = {});
        void ShowWorld(Mode mode, const std::string& focusUri);
        void Present(std::vector<Entry> entries, const Layout* placed, Mode mode, const std::string& focusUri, unsigned generation);
        void SeedWorld();
        void Enter(int index);
        void Up(int levels = 1);
        // Flies out (Mode::Up) or in, then shows the top of `stack`, selecting `focusUri`.
        void GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri);
        // The world followed by the folders from Home (or the root) down to `uri`.
        std::vector<Folder> StackFor(const std::string& uri, const std::string& name = {}) const;
        // Asks for a path; `retry` is one that was not found, to fix.
        void GoToLocation(const std::string& retry = {});
        bool IsDoor(const std::string& uri) const;

        void Invalidate();
        void Animate();
        static gboolean OnTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data);
        void Ambient();
        static gboolean OnAmbient(gpointer data);
        float Clock();
        void Render(int width, int height);

        Mat4 ViewProjection() const;
        Ray RayAt(double x, double y) const;
        // Where a point in the world appears in the window.
        WindowPoint ScreenPoint(Vec3 world) const;
        void SetHover(int index);
        void SetLandHover(std::optional<LandPick> pick);
        void ShowCard(int index);
        void CancelCard();
        std::string Describe(const Entry& entry) const;

        void OnClick(double x, double y);
        void ShowDesktop();
        void OnContextMenu(double x, double y);
        bool OnKey(guint keyval, GdkModifierType state);
        void OnKeyReleased(guint keyval);
        void UpdateGlide();
        void ToggleWalk();
        void MoveSelection(int dx, int dz);
        void OnDragBegin(int button, double x, double y);
        void OnDrag(int button, double x, double y, double dx, double dy);
        void OnDragEnd();
        bool OnDrop(double x, double y, const std::vector<std::string>& items);

        // File actions on an entry (or on the current folder when uri is empty).
        void OpenEntry(const std::string& uri);
        void TrashEntry(const std::string& uri);
        void RenameEntry(const std::string& uri);
        void NewFolder();
        void CopyPath(const std::string& uri);
        void ShowInFiles(const std::string& uri, bool open);
        void Refresh();
        std::string SelectedUri() const;

        // World actions.
        const WorldObject* ObjectFor(const std::string& uri) const;
        void AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near);
        void AddFiles(bool folders);
        void AddUrl();
        void AddCommand();
        void EditObject(const std::string& uri);
        void RemoveObject(const std::string& uri);
        void PinToWorld(const std::string& uri);
        void RunCommand(const std::string& id);

        // Live system and commands.
        void UpdateMarks();
        void SyncLandLabels();
        void CommandTimer();
        void ApplyRunning();

        bool IsDark() const;
        static void OnColorSchemeChanged(GSettings* settings, const char* key, gpointer data);

        Options m_options;
        Config m_config;
        std::unique_ptr<Window> m_window;
        GlRenderer m_renderer;
        Scene m_scene;
        Camera m_camera;
        FsService m_fs;
        World m_world;
        CommandRunner m_commands;
        SystemMonitor m_monitor;
        Landscape m_landscape;
        GSettings* m_interfaceSettings{};
        bool m_dark{true};

        std::vector<Folder> m_stack;
        unsigned m_generation{};
        bool m_busy{};
        bool m_realized{};
        bool m_paused{};
        guint m_tick{};
        gint64 m_lastFrameTime{};
        guint m_ambientTimer{};
        unsigned m_ambientInterval{};
        gint64 m_clockStart{};
        guint m_commandTimer{};
        guint m_cardTimer{};
        std::string m_menuUri;
        std::optional<Vec3> m_menuPoint;
        std::string m_capturePath;

        std::set<guint> m_held;
        int m_dragIndex{-1};
        bool m_dragMoved{};
        float m_dragOffsetX{}, m_dragOffsetZ{};
        double m_dragStartX{}, m_dragStartY{};
        std::optional<LandPick> m_landHover;
        std::string m_landKeyRequested;
    };
}
