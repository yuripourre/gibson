#include "App.h"

#include "BuiltinFormats.h"
#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "KeyboardInput.h"
#include "PointerInput.h"
#include "Sharing.h"
#include "ShellBridge.h"
#include "Walking.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "WorldActions.h"

#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr const char* InterfaceSchema = "org.gnome.desktop.interface";

        App* Self(gpointer data)
        {
            return static_cast<App*>(data);
        }
    }

    AppContext::AppContext(Options options)
        : options{std::move(options)}
        , config{Config::Load()}
        , formats{MakeBuiltinFormats()}
        , scene{formats}
        , reader{formats}
        , lister{reader}
        , stats{reader}
        , world{config.world}
        , models{config.models}
        , commands{config.terminal}
    {
        if (!this->options.root.empty())
        {
            config.root = this->options.root;
        }
    }

    App::App(GtkApplication* application, Options options)
        : m_app{std::move(options)}
        , m_frames{std::make_unique<FrameLoop>(m_app)}
        , m_highlights{std::make_unique<Highlights>(m_app)}
        , m_navigator{std::make_unique<Navigator>(m_app)}
        , m_marks{std::make_unique<LiveMarks>(m_app)}
        , m_files{std::make_unique<FileActions>(m_app)}
        , m_worldActions{std::make_unique<WorldActions>(m_app)}
        , m_pointer{std::make_unique<PointerInput>(m_app)}
        , m_keyboard{std::make_unique<KeyboardInput>(m_app)}
        , m_sharing{std::make_unique<Sharing>(m_app)}
    {
        m_app.frames = m_frames.get();
        m_app.highlights = m_highlights.get();
        m_app.navigator = m_navigator.get();
        m_app.marks = m_marks.get();
        m_app.files = m_files.get();
        m_app.worldActions = m_worldActions.get();
        m_app.sharing = m_sharing.get();

        if (GSettingsSchemaSource* source = g_settings_schema_source_get_default())
        {
            if (g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, InterfaceSchema, TRUE))
            {
                if (g_settings_schema_has_key(schema, "color-scheme"))
                {
                    m_interfaceSettings = g_settings_new(InterfaceSchema);
                    g_signal_connect(m_interfaceSettings, "changed::color-scheme", G_CALLBACK(&App::OnColorSchemeChanged), this);
                }
            }
        }
        m_app.dark = IsDark();
        m_app.landscape.SetTheme(m_app.dark);

        PointerInput& pointer = *m_pointer;
        KeyboardInput& keyboard = *m_keyboard;
        Window::Callbacks callbacks;
        callbacks.realize = [this](bool useEs) {
            m_app.renderer.Realize(useEs, m_app.options.windowed);
            m_app.scene.Upload(m_app.renderer);
            m_app.landscape.Upload(m_app.renderer);
            m_app.realized = true;
            m_marks->ForgetLabels();
            m_marks->SyncLandLabels();
            m_marks->SyncLandIcons();
        };
        callbacks.unrealize = [this]() {
            m_app.realized = false;
            m_app.renderer.Unrealize();
        };
        callbacks.resize = [this](int, int) { m_frames->Invalidate(); };
        callbacks.render = [this](int width, int height) { m_frames->Render(width, height); };
        callbacks.motion = [&pointer](double x, double y) { pointer.OnMotion(x, y); };
        callbacks.leave = [&pointer]() { pointer.OnLeave(); };
        callbacks.click = [&pointer](double x, double y) { pointer.OnClick(x, y); };
        callbacks.doubleClick = [&pointer](double x, double y) { pointer.OnDoubleClick(x, y); };
        callbacks.contextMenu = [&pointer](double x, double y) { pointer.OnContextMenu(x, y); };
        callbacks.back = [this]() { m_navigator->Up(); };
        callbacks.dragBegin = [&pointer](int button, double x, double y) { pointer.OnDragBegin(button, x, y); };
        callbacks.drag = [&pointer](int button, double x, double y, double dx, double dy) { pointer.OnDrag(button, x, y, dx, dy); };
        callbacks.dragEnd = [&pointer](int) { pointer.OnDragEnd(); };
        callbacks.scroll = [&pointer](double steps) { pointer.OnScroll(steps); };
        callbacks.key = [&keyboard](guint keyval, GdkModifierType state) { return keyboard.OnKey(keyval, state); };
        callbacks.keyReleased = [&keyboard](guint keyval) { keyboard.OnKeyReleased(keyval); };
        callbacks.focusLost = [&keyboard]() { keyboard.ReleaseKeys(); };
        callbacks.dragOver = [&pointer](double x, double y, int count) { return pointer.OnDragOver(x, y, count); };
        callbacks.dragLeave = [&pointer]() { pointer.OnDragLeave(); };
        callbacks.drop = [&pointer](double x, double y, const std::vector<std::string>& items) { return pointer.OnDrop(x, y, items); };

        m_app.window = std::make_unique<Window>(application, m_app.options.windowed, std::move(callbacks));
        m_app.window->SetDark(m_app.dark);

        // Context-menu actions ("scene.open", ...), on whatever the menu was opened on.
        static const GActionEntry actions[] = {
            {"open", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_files->OpenEntry(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"rename", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_files->RenameEntry(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"trash", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_files->TrashEntry(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"copy-path", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_files->CopyPath(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"show-in-files", +[](GSimpleAction*, GVariant*, gpointer data) {
                auto* self = Self(data);
                const int index = self->m_app.scene.IndexOf(self->m_app.menuUri);
                const bool folder = index < 0 || self->m_app.formats.RoleOf(self->m_app.scene.Entries()[index]) == Role::Container;
                self->m_files->ShowInFiles(self->m_app.menuUri, folder);
            }, nullptr, nullptr, nullptr, {}},
            {"new-folder", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_files->NewFolder(); }, nullptr, nullptr, nullptr, {}},
            {"up", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_navigator->Up(); }, nullptr, nullptr, nullptr, {}},
            {"refresh", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_navigator->Refresh(); }, nullptr, nullptr, nullptr, {}},
            {"edit", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->EditObject(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"remove", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->RemoveObject(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"add-file", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AddFiles(false); }, nullptr, nullptr, nullptr, {}},
            {"add-folder", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AddFiles(true); }, nullptr, nullptr, nullptr, {}},
            {"add-url", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AddUrl(); }, nullptr, nullptr, nullptr, {}},
            {"add-command", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AddCommand(); }, nullptr, nullptr, nullptr, {}},
            {"add-to-world", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->PinToWorld(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"peer-open", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_sharing->OpenDoor(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"peer-pair", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_sharing->OpenDoor(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"peer-forget", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_sharing->ForgetDoor(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"peer-block", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_sharing->BlockDoor(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"save-to-public", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_sharing->SaveToPublic(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"walk", +[](GSimpleAction*, GVariant*, gpointer data) { ToggleWalk(Self(data)->m_app); }, nullptr, nullptr, nullptr, {}},
            {"go-to", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_navigator->GoToLocation(); }, nullptr, nullptr, nullptr, {}},
            {"assign-file", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AssignFile(Self(data)->m_app.menuUri, false); }, nullptr, nullptr, nullptr, {}},
            {"assign-folder", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AssignFile(Self(data)->m_app.menuUri, true); }, nullptr, nullptr, nullptr, {}},
            {"assign-url", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AssignUrl(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"assign-command", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->AssignCommand(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"change-look", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->ChangeLook(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
            {"default-look", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->m_worldActions->DefaultLook(Self(data)->m_app.menuUri); }, nullptr, nullptr, nullptr, {}},
        };
        GSimpleActionGroup* group = g_simple_action_group_new();
        g_action_map_add_action_entries(G_ACTION_MAP(group), actions, G_N_ELEMENTS(actions), this);
        gtk_widget_insert_action_group(GTK_WIDGET(m_app.window->Gtk()), "scene", G_ACTION_GROUP(group));
        g_object_unref(group);

        m_app.commands.SetChanged([this](const std::string&) {
            m_marks->UpdateMarks();
            m_marks->CommandTimer();
            const int hovered = m_app.scene.Hovered();
            if (hovered >= 0 && m_app.formats.RoleOf(m_app.scene.Entries()[hovered]) == Role::Command && !m_highlights->CardPending())
            {
                m_highlights->ShowCard(hovered);
            }
        });
        if (m_app.config.telemetry)
        {
            m_app.monitor.Start([this](const SystemSnapshot& snapshot) {
                m_app.landscape.SetSnapshot(snapshot, m_frames->Clock());
                m_sharing->OnSnapshot(snapshot);
                m_frames->Ambient();
            });
            // The apps' open windows, asked for again whenever they change.
            m_windows.Start([this]() { RefreshWindows(); });
            RefreshWindows();
        }

        m_navigator->Start();
        m_sharing->Start();
    }

    App::~App()
    {
        m_sharing.reset();
        m_app.sharing = nullptr;
        m_highlights->CancelCard();
        m_frames->Stop();
        m_marks->StopCommandTimer();
        if (m_interfaceSettings)
        {
            g_signal_handlers_disconnect_by_data(m_interfaceSettings, this);
            g_object_unref(m_interfaceSettings);
        }
        m_app.window.reset();
    }

    void App::Reload()
    {
        m_navigator->Refresh();
    }

    void App::SetPaused(bool paused)
    {
        if (paused == m_app.paused)
        {
            return;
        }
        m_app.paused = paused;
        std::cout << (paused ? "paused" : "resumed") << std::endl;
        if (paused)
        {
            m_highlights->CancelCard();
            m_keyboard->ReleaseKeys();
            m_frames->Stop();
            m_marks->StopCommandTimer();
        }
        m_sharing->SetWatching(!paused);
        m_marks->ApplyRunning();
        if (!paused)
        {
            m_marks->CommandTimer();
            m_frames->Animate();
            m_frames->Ambient();
            m_frames->Invalidate();
        }
    }

    bool App::IsDark() const
    {
        if (m_interfaceSettings == nullptr)
        {
            return true;
        }
        g_autofree char* scheme = g_settings_get_string(m_interfaceSettings, "color-scheme");
        return g_strcmp0(scheme, "prefer-light") != 0 && g_strcmp0(scheme, "default") != 0;
    }

    void App::OnColorSchemeChanged(GSettings*, const char*, gpointer data)
    {
        auto* self = Self(data);
        AppContext& app = self->m_app;
        app.dark = self->IsDark();
        app.window->SetDark(app.dark);
        app.scene.SetTheme(app.dark);
        app.scene.Upload(app.renderer);
        app.landscape.SetTheme(app.dark);
        self->m_frames->Ambient();
        self->m_frames->Invalidate();
    }

    // ----- Development hooks -----

    void App::Capture(const std::string& path)
    {
        m_frames->Capture(path);
    }

    void App::RefreshWindows()
    {
        ListWindows([this](std::optional<std::vector<OpenWindow>> windows) {
            if (windows)
            {
                m_app.landscape.SetWindows(std::move(*windows));
                m_frames->Ambient();
            }
        });
    }

    void App::SimulateKey(const std::string& name)
    {
        m_keyboard->SimulateKey(name);
    }

    void App::Hover(int index)
    {
        m_highlights->SetHover(index);
    }

    void App::Select(int index)
    {
        m_highlights->Select(index);
    }

    void App::Activate(int index)
    {
        m_files->Activate(index);
    }

    void App::OpenDoor(const std::string& uri)
    {
        m_sharing->OpenDoor(uri);
    }

    void App::Spin(double pixels)
    {
        m_app.camera.Orbit(static_cast<float>(pixels), 0);
        m_frames->Animate();
    }

    void App::MenuAction(const std::string& action)
    {
        const std::string selected = m_highlights->SelectedUri();
        m_app.menuUri = selected.empty() ? m_navigator->Stack().back().uri : selected;
        m_app.menuPoint.reset();
        gtk_widget_activate_action(GTK_WIDGET(m_app.window->Gtk()), ("scene." + action).c_str(), nullptr);
    }

    void App::AddToWorld(const std::string& spec)
    {
        m_worldActions->AddToWorld(spec);
    }
}
