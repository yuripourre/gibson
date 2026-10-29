#include "App.h"

#include "Popups.h"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr const char* InterfaceSchema = "org.gnome.desktop.interface";
        constexpr guint CardDelayMs = 350;

        std::string FormatSize(double bytes)
        {
            const char* units[] = {"bytes", "kB", "MB", "GB", "TB"};
            int unit = 0;
            while (bytes >= 1000 && unit < 4)
            {
                bytes /= 1000;
                ++unit;
            }
            char text[32];
            if (unit == 0)
            {
                std::snprintf(text, sizeof(text), "%.0f bytes", bytes);
            }
            else
            {
                std::snprintf(text, sizeof(text), bytes < 10 ? "%.1f %s" : "%.0f %s", bytes, units[unit]);
            }
            return text;
        }

        std::string FormatDate(double seconds)
        {
            g_autoptr(GDateTime) when = g_date_time_new_from_unix_local(static_cast<gint64>(seconds));
            g_autoptr(GDateTime) now = g_date_time_new_now_local();
            if (when == nullptr)
            {
                return {};
            }
            const bool sameYear = g_date_time_get_year(when) == g_date_time_get_year(now);
            const bool today = sameYear && g_date_time_get_day_of_year(when) == g_date_time_get_day_of_year(now);
            g_autofree char* text = g_date_time_format(when, today ? "Today %H:%M" : sameYear ? "%b %-d, %H:%M" : "%b %-d, %Y");
            return text ? text : "";
        }

        std::string Describe(const Entry& entry)
        {
            std::string head;
            if (entry.kind == Kind::Folder)
            {
                head = entry.childCount >= 100 ? "100+ items" : std::to_string(entry.childCount) + (entry.childCount == 1 ? " item" : " items");
            }
            else
            {
                head = FormatSize(entry.size);
            }
            const std::string when = entry.mtime > 0 ? FormatDate(entry.mtime) : "";
            return when.empty() ? head : head + "  ·  " + when;
        }

        App* Self(gpointer data)
        {
            return static_cast<App*>(data);
        }
    }

    App::App(GtkApplication* application, Options options)
        : m_options{std::move(options)}
        , m_config{Config::Load()}
    {
        if (!m_options.root.empty())
        {
            m_config.root = m_options.root;
        }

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
        m_dark = IsDark();

        Window::Callbacks callbacks;
        callbacks.realize = [this](bool useEs) {
            m_renderer.Realize(useEs, m_options.windowed);
            m_scene.Upload(m_renderer);
            m_realized = true;
        };
        callbacks.unrealize = [this]() {
            m_realized = false;
            m_renderer.Unrealize();
        };
        callbacks.resize = [this](int, int) { Invalidate(); };
        callbacks.render = [this](int width, int height) { Render(width, height); };
        callbacks.motion = [this](double x, double y) {
            if (!m_busy)
            {
                SetHover(m_scene.PickEntry(RayAt(x, y)));
            }
        };
        callbacks.leave = [this]() { SetHover(-1); };
        callbacks.click = [this](double x, double y) { OnClick(x, y); };
        callbacks.doubleClick = [this](double x, double y) {
            if (!m_busy)
            {
                Activate(m_scene.PickEntry(RayAt(x, y)));
            }
        };
        callbacks.contextMenu = [this](double x, double y) { OnContextMenu(x, y); };
        callbacks.back = [this]() { Up(); };
        callbacks.drag = [this](int button, double dx, double dy) {
            if (m_busy)
            {
                return;
            }
            SetHover(-1);
            if (button == 1)
            {
                m_camera.Orbit(static_cast<float>(dx), static_cast<float>(dy));
            }
            else
            {
                m_camera.Pan(static_cast<float>(dx), static_cast<float>(dy));
            }
            Animate();
        };
        callbacks.scroll = [this](double steps) {
            if (!m_busy)
            {
                SetHover(-1);
                m_camera.Zoom(static_cast<float>(steps));
                Animate();
            }
        };
        callbacks.key = [this](guint keyval, GdkModifierType state) { return OnKey(keyval, state); };

        m_window = std::make_unique<Window>(application, m_options.windowed, std::move(callbacks));
        m_window->SetDark(m_dark);

        // Context-menu actions ("scene.open", ...).
        static const GActionEntry actions[] = {
            {"open", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->OpenEntry(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"rename", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->RenameEntry(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"trash", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->TrashEntry(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"copy-path", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->CopyPath(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"show-in-files", +[](GSimpleAction*, GVariant*, gpointer data) {
                auto* self = Self(data);
                const int index = self->m_scene.IndexOf(self->m_menuUri);
                const bool folder = index < 0 || self->m_scene.Entries()[index].kind == Kind::Folder;
                self->ShowInFiles(self->m_menuUri, folder);
            }, nullptr, nullptr, nullptr, {}},
            {"new-folder", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->NewFolder(); }, nullptr, nullptr, nullptr, {}},
            {"up", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->Up(); }, nullptr, nullptr, nullptr, {}},
            {"refresh", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->Refresh(); }, nullptr, nullptr, nullptr, {}},
        };
        GSimpleActionGroup* group = g_simple_action_group_new();
        g_action_map_add_action_entries(G_ACTION_MAP(group), actions, G_N_ELEMENTS(actions), this);
        gtk_widget_insert_action_group(GTK_WIDGET(m_window->Gtk()), "scene", G_ACTION_GROUP(group));
        g_object_unref(group);

        g_autoptr(GFile) root = g_file_new_for_path(m_config.root.c_str());
        g_autofree char* rootUri = g_file_get_uri(root);
        g_autofree char* rootName = g_file_get_basename(root);
        m_stack.push_back({rootUri, rootName ? rootName : "/"});
        Show(Mode::Start);
    }

    App::~App()
    {
        CancelCard();
        if (m_tick)
        {
            gtk_widget_remove_tick_callback(m_window->Area(), m_tick);
        }
        if (m_interfaceSettings)
        {
            g_signal_handlers_disconnect_by_data(m_interfaceSettings, this);
            g_object_unref(m_interfaceSettings);
        }
        m_window.reset();
    }

    // ----- Navigation -----

    void App::Show(Mode mode, const std::string& focusUri)
    {
        const unsigned generation = ++m_generation;
        const std::string uri = m_stack.back().uri;

        m_fs.List(uri, m_config.showHidden, m_config.maxItems, [this, generation, mode, focusUri, uri](std::shared_ptr<Listing> listing, const std::string& error) {
            if (generation != m_generation)
            {
                return;
            }
            if (!listing)
            {
                std::cerr << "cannot list " << uri << ": " << error << std::endl;
                // The folder vanished (deleted or unmounted); fall back to its parent.
                if (m_stack.size() > 1)
                {
                    m_stack.pop_back();
                    Show(Mode::Refresh);
                }
                else
                {
                    m_busy = false;
                }
                return;
            }
            if (listing->truncated)
            {
                std::cerr << uri << ": showing the first " << listing->entries.size() << " entries" << std::endl;
            }

            std::set<std::string> appearing;
            std::string selectedUri = focusUri;
            if (mode == Mode::Refresh)
            {
                std::set<std::string> previous;
                for (const Entry& entry : m_scene.Entries())
                {
                    previous.insert(entry.uri);
                }
                for (const Entry& entry : listing->entries)
                {
                    if (!previous.count(entry.uri))
                    {
                        appearing.insert(entry.uri);
                    }
                }
                selectedUri = SelectedUri();
            }

            std::vector<Entry> entries = std::move(listing->entries);
            SortEntries(entries);
            CancelCard();
            m_scene.SetEntries(std::move(entries), appearing, mode != Mode::Refresh);
            m_scene.SetTheme(m_dark);
            m_scene.SetHighlight(-1, m_scene.IndexOf(selectedUri));
            m_scene.Upload(m_renderer);

            m_fs.Watch(uri, [this](const std::string& changed) {
                if (!m_busy && changed == m_stack.back().uri)
                {
                    Show(Mode::Refresh);
                }
            });

            std::vector<std::string> crumbs;
            for (const Folder& folder : m_stack)
            {
                crumbs.push_back(folder.name);
            }
            RasterizeText(m_scene.TextRequests(crumbs), [this, generation, count = crumbs.size()](std::shared_ptr<TextImage> image) {
                if (generation == m_generation && image)
                {
                    m_scene.SetTextRects(*image, count, m_renderer);
                    m_renderer.SetTextAtlas(std::move(image));
                    Invalidate();
                }
            });
            auto thumbs = m_scene.ThumbRequests();
            if (!thumbs.empty())
            {
                LoadThumbnails(std::move(thumbs), [this, generation](std::shared_ptr<ThumbImage> image) {
                    if (generation == m_generation && image)
                    {
                        m_scene.SetThumbTiles(*image, m_renderer);
                        m_renderer.SetThumbAtlas(std::move(image));
                        Invalidate();
                    }
                });
            }

            if (mode != Mode::Refresh)
            {
                const CameraPose home = Camera::HomePose(m_scene.GetLayout());
                CameraPose start = home;
                start.radius *= mode == Mode::Start ? 1.25f : mode == Mode::Enter ? 0.6f : 1.45f;
                m_camera.pose = start;
                m_camera.FlyTo(home, mode == Mode::Start ? 0.9f : 0.42f, [this]() { m_busy = false; });
            }
            Animate();
            Invalidate();
        });
    }

    void App::Enter(int index)
    {
        const auto& entries = m_scene.Entries();
        if (m_busy || index < 0 || index >= static_cast<int>(entries.size()) || entries[index].kind != Kind::Folder)
        {
            return;
        }
        m_busy = true;
        SetHover(-1);
        const Folder folder{entries[index].uri, entries[index].name};
        const Vec3 anchor = m_scene.Anchor(index);
        CameraPose to = m_camera.pose;
        to.target = {anchor.x, 0, anchor.z};
        to.radius = std::max(Camera::MinRadius, m_camera.pose.radius * 0.3f);
        m_camera.FlyTo(to, 0.32f, [this, folder]() {
            m_stack.push_back(folder);
            Show(Mode::Enter);
        });
        Animate();
    }

    void App::Up(int levels)
    {
        if (m_busy || m_stack.size() <= 1)
        {
            return;
        }
        m_busy = true;
        SetHover(-1);
        levels = std::min<int>(levels, static_cast<int>(m_stack.size()) - 1);
        const std::string leaving = m_stack[m_stack.size() - levels].uri;
        CameraPose to = m_camera.pose;
        to.radius = std::min(Camera::MaxRadius, m_camera.pose.radius * 1.5f);
        m_camera.FlyTo(to, 0.24f, [this, levels, leaving]() {
            m_stack.resize(m_stack.size() - levels);
            Show(Mode::Up, leaving);
        });
        Animate();
    }

    void App::Refresh()
    {
        Show(Mode::Refresh);
    }

    void App::Reload()
    {
        Refresh();
    }

    // ----- Frames -----

    void App::Invalidate()
    {
        if (!m_paused && m_window)
        {
            m_window->QueueRender();
        }
    }

    void App::Animate()
    {
        if (m_paused || m_tick || !m_window)
        {
            return;
        }
        m_lastFrameTime = 0;
        m_tick = gtk_widget_add_tick_callback(m_window->Area(), &App::OnTick, this, nullptr);
    }

    gboolean App::OnTick(GtkWidget*, GdkFrameClock* clock, gpointer data)
    {
        auto* self = Self(data);
        const gint64 now = gdk_frame_clock_get_frame_time(clock);
        const float seconds = self->m_lastFrameTime ? std::min(0.05f, (now - self->m_lastFrameTime) / 1e6f) : 1 / 60.0f;
        self->m_lastFrameTime = now;

        const bool cameraMoving = self->m_camera.Step(seconds);
        const bool sceneMoving = self->m_scene.Step(seconds, self->m_renderer);
        self->Invalidate();
        if (!cameraMoving && !sceneMoving)
        {
            // Settled: stop ticking until the next change.
            self->m_tick = 0;
            return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
    }

    Mat4 App::ViewProjection() const
    {
        const float aspect = static_cast<float>(std::max(1, m_window->Width())) / std::max(1, m_window->Height());
        return m_camera.Projection(aspect) * m_camera.View();
    }

    void App::Render(int width, int height)
    {
        if (!m_realized)
        {
            return;
        }
        const float aspect = static_cast<float>(width) / height;
        FrameParams frame{m_camera.Projection(aspect) * m_camera.View(), m_camera.Position(), &PaletteFor(m_dark),
            m_camera.pose.radius * 1.5f, m_camera.pose.radius * 3.5f};
        m_renderer.Render(frame, width, height);
        if (!m_capturePath.empty())
        {
            m_renderer.Capture(m_capturePath, width, height);
            m_capturePath.clear();
        }
    }

    Ray App::RayAt(double x, double y) const
    {
        const float nx = static_cast<float>(2 * x / std::max(1, m_window->Width()) - 1);
        const float ny = static_cast<float>(1 - 2 * y / std::max(1, m_window->Height()));
        const Mat4 inverse = Inverse(ViewProjection());
        const Vec3 nearPoint = inverse.Project({nx, ny, -1});
        const Vec3 farPoint = inverse.Project({nx, ny, 1});
        return {nearPoint, Normalize(farPoint - nearPoint)};
    }

    // ----- Hover, selection, card -----

    void App::SetHover(int index)
    {
        if (index == m_scene.Hovered())
        {
            return;
        }
        CancelCard();
        m_scene.SetHighlight(index, m_scene.Selected());
        if (index >= 0)
        {
            m_cardTimer = g_timeout_add_once(CardDelayMs, [](gpointer data) {
                auto* self = Self(data);
                self->m_cardTimer = 0;
                self->ShowCard(self->m_scene.Hovered());
            }, this);
        }
        Animate();
    }

    void App::ShowCard(int index)
    {
        if (index < 0 || m_busy)
        {
            return;
        }
        const Vec3 anchor = m_scene.Anchor(index) + Vec3{0, 0.25f, 0};
        const Vec3 ndc = ViewProjection().Project(anchor);
        const double x = (ndc.x * 0.5 + 0.5) * m_window->Width();
        const double y = (0.5 - ndc.y * 0.5) * m_window->Height();
        const Entry& entry = m_scene.Entries()[index];
        m_window->ShowCard(entry.name, Describe(entry), x, y);
    }

    void App::CancelCard()
    {
        if (m_cardTimer)
        {
            g_source_remove(m_cardTimer);
            m_cardTimer = 0;
        }
        if (m_window)
        {
            m_window->HideCard();
        }
    }

    void App::Hover(int index)
    {
        SetHover(index);
    }

    void App::Select(int index)
    {
        m_scene.SetHighlight(m_scene.Hovered(), index);
        Animate();
    }

    void App::Activate(int index)
    {
        const auto& entries = m_scene.Entries();
        if (index < 0 || index >= static_cast<int>(entries.size()))
        {
            return;
        }
        if (entries[index].kind == Kind::Folder)
        {
            Enter(index);
        }
        else
        {
            OpenEntry(entries[index].uri);
        }
    }

    std::string App::SelectedUri() const
    {
        const int selected = m_scene.Selected();
        return selected >= 0 ? m_scene.Entries()[selected].uri : std::string{};
    }

    // ----- Input -----

    void App::OnClick(double x, double y)
    {
        if (m_busy)
        {
            return;
        }
        const Ray ray = RayAt(x, y);
        const int crumb = m_scene.PickCrumb(ray);
        if (crumb >= 0 && crumb < static_cast<int>(m_stack.size()) - 1)
        {
            Up(static_cast<int>(m_stack.size()) - 1 - crumb);
            return;
        }
        Select(m_scene.PickEntry(ray));
    }

    void App::OnContextMenu(double x, double y)
    {
        if (m_busy)
        {
            return;
        }
        CancelCard();
        const int index = m_scene.PickEntry(RayAt(x, y));
        Select(index);
        MenuContext context{index >= 0, false, m_stack.size() > 1};
        if (index >= 0)
        {
            m_menuUri = m_scene.Entries()[index].uri;
            context.isFolder = m_scene.Entries()[index].kind == Kind::Folder;
        }
        else
        {
            m_menuUri = m_stack.back().uri;
        }
        ShowContextMenu(m_window->Area(), x, y, context);
    }

    bool App::OnKey(guint keyval, GdkModifierType state)
    {
        const bool ctrl = state & GDK_CONTROL_MASK;
        const bool shift = state & GDK_SHIFT_MASK;
        const std::string selected = SelectedUri();
        switch (keyval)
        {
            case GDK_KEY_BackSpace:
            case GDK_KEY_Back:
                Up();
                return true;
            case GDK_KEY_Return:
            case GDK_KEY_KP_Enter:
                Activate(m_scene.Selected());
                return true;
            case GDK_KEY_Delete:
                if (!selected.empty())
                {
                    TrashEntry(selected);
                }
                return true;
            case GDK_KEY_F2:
                if (!selected.empty())
                {
                    RenameEntry(selected);
                }
                return true;
            case GDK_KEY_F5:
                Refresh();
                return true;
            case GDK_KEY_Escape:
                Select(-1);
                return true;
            case GDK_KEY_Left:
            case GDK_KEY_Right:
            case GDK_KEY_Up:
            case GDK_KEY_Down:
                MoveSelection(keyval);
                return true;
            default:
                break;
        }
        const guint lower = gdk_keyval_to_lower(keyval);
        if (ctrl && shift && lower == GDK_KEY_n)
        {
            NewFolder();
            return true;
        }
        if (ctrl && !shift && lower == GDK_KEY_c)
        {
            CopyPath(selected);
            return true;
        }
        return false;
    }

    void App::MoveSelection(guint keyval)
    {
        const int count = static_cast<int>(m_scene.Entries().size());
        if (count == 0)
        {
            return;
        }
        const int selected = m_scene.Selected();
        if (selected < 0)
        {
            Select(0);
            return;
        }
        const int cols = m_scene.GetLayout().cols;
        const int step = keyval == GDK_KEY_Left ? -1 : keyval == GDK_KEY_Right ? 1 : keyval == GDK_KEY_Up ? -cols : cols;
        const int next = selected + step;
        if (next >= 0 && next < count)
        {
            Select(next);
        }
    }

    // ----- File actions -----

    void App::OpenEntry(const std::string& uri)
    {
        const int index = m_scene.IndexOf(uri);
        if (index >= 0 && m_scene.Entries()[index].kind == Kind::Folder)
        {
            Enter(index);
            return;
        }
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        m_fs.Open(uri, G_APP_LAUNCH_CONTEXT(context), [](const std::string& error) {
            if (!error.empty())
            {
                std::cerr << "open failed: " << error << std::endl;
            }
        });
    }

    void App::TrashEntry(const std::string& uri)
    {
        m_fs.Trash(uri, [this](const std::string& error) {
            if (!error.empty())
            {
                std::cerr << "trash failed: " << error << std::endl;
            }
            Refresh();
        });
    }

    void App::RenameEntry(const std::string& uri)
    {
        const int index = m_scene.IndexOf(uri);
        if (index < 0)
        {
            return;
        }
        const Entry& entry = m_scene.Entries()[index];
        const bool folder = entry.kind == Kind::Folder;
        AskForName(m_window->Gtk(), folder ? "Rename Folder" : "Rename File", "_Rename", entry.name, !folder,
            [this, uri](std::optional<std::string> name) {
                if (!name)
                {
                    return;
                }
                m_fs.Rename(uri, *name, [this](const std::string& error) {
                    if (!error.empty())
                    {
                        std::cerr << "rename failed: " << error << std::endl;
                    }
                    Refresh();
                });
            });
    }

    void App::NewFolder()
    {
        AskForName(m_window->Gtk(), "New Folder", "_Create", "Untitled Folder", false, [this](std::optional<std::string> name) {
            if (!name)
            {
                return;
            }
            m_fs.MakeDirectory(m_stack.back().uri, *name, [this](const std::string& error) {
                if (!error.empty())
                {
                    std::cerr << "new folder failed: " << error << std::endl;
                }
                Refresh();
            });
        });
    }

    void App::CopyPath(const std::string& uri)
    {
        const std::string target = uri.empty() ? m_stack.back().uri : uri;
        g_autoptr(GFile) file = g_file_new_for_uri(target.c_str());
        g_autofree char* path = g_file_get_path(file);
        CopyToClipboard(m_window->Area(), path ? path : target);
    }

    void App::ShowInFiles(const std::string& uri, bool open)
    {
        m_fs.ShowInFileManager(uri.empty() ? m_stack.back().uri : uri, open, [](const std::string& error) {
            if (!error.empty())
            {
                std::cerr << "show in files failed: " << error << std::endl;
            }
        });
    }

    // ----- State from outside -----

    void App::SetPaused(bool paused)
    {
        if (paused == m_paused)
        {
            return;
        }
        m_paused = paused;
        std::cout << (paused ? "paused" : "resumed") << std::endl;
        if (paused)
        {
            CancelCard();
            if (m_tick)
            {
                gtk_widget_remove_tick_callback(m_window->Area(), m_tick);
                m_tick = 0;
            }
        }
        else
        {
            Animate();
            Invalidate();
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
        self->m_dark = self->IsDark();
        self->m_window->SetDark(self->m_dark);
        self->m_scene.SetTheme(self->m_dark);
        self->m_scene.Upload(self->m_renderer);
        self->Invalidate();
    }

    // ----- Development hooks -----

    void App::Capture(const std::string& path)
    {
        m_capturePath = path;
        m_window->QueueRender();
    }

    void App::SimulateKey(const std::string& name)
    {
        // "ctrl+shift+n" style.
        GdkModifierType state = static_cast<GdkModifierType>(0);
        std::string key = name;
        for (const auto& [prefix, mask] : {std::pair{"ctrl+", GDK_CONTROL_MASK}, std::pair{"shift+", GDK_SHIFT_MASK}})
        {
            const std::string p = prefix;
            if (key.rfind(p, 0) == 0)
            {
                state = static_cast<GdkModifierType>(state | mask);
                key = key.substr(p.size());
            }
        }
        const guint keyval = gdk_keyval_from_name(key.c_str());
        if (keyval != GDK_KEY_VoidSymbol)
        {
            OnKey(keyval, state);
        }
    }

    void App::Spin(double pixels)
    {
        m_camera.Orbit(static_cast<float>(pixels), 0);
        Animate();
    }

    void App::MenuAction(const std::string& action)
    {
        const std::string selected = SelectedUri();
        m_menuUri = selected.empty() ? m_stack.back().uri : selected;
        gtk_widget_activate_action(GTK_WIDGET(m_window->Gtk()), ("scene." + action).c_str(), nullptr);
    }
}
