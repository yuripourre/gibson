#include "App.h"

#include "Format.h"
#include "Popups.h"
#include "Signs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <set>
#include <tuple>

namespace Gibson
{
    namespace
    {
        constexpr const char* InterfaceSchema = "org.gnome.desktop.interface";
        constexpr guint CardDelayMs = 350;
        constexpr const char* WorldUri = "gibson:world";
        constexpr const char* CommandScheme = "gibson-command:";
        // The landscape's clock is rebased every hour to keep float precision.
        constexpr double ClockSpan = 3600;
        // Placed objects snap to this grid.
        constexpr float Snap = 0.25f;
        // A simulated movement key is held this long.
        constexpr guint SimulatedHoldMs = 500;
        // The GNOME Shell extension's interface (extension/extension.js).
        constexpr const char* ShellBusName = "org.gnome.Shell";
        constexpr const char* ShellPath = "/io/github/yuripourre/Gibson/Shell";
        constexpr const char* ShellInterface = "io.github.yuripourre.Gibson.Shell";
        // Pointer travel (logical pixels) before pressing an object becomes moving it.
        constexpr double MoveThreshold = 5;
        // Launcher icons are looked up at the thumbnail tile size.
        constexpr int IconSize = 128;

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

        std::string HostOf(const std::string& url)
        {
            g_autoptr(GUri) uri = g_uri_parse(url.c_str(), G_URI_FLAGS_NONE, nullptr);
            const char* host = uri ? g_uri_get_host(uri) : nullptr;
            if (host == nullptr || host[0] == '\0')
            {
                return url;
            }
            return g_str_has_prefix(host, "www.") ? host + 4 : host;
        }

        // "example.com" → "https://example.com"; anything with a scheme stays.
        std::string NormalizeUrl(const std::string& text)
        {
            return text.find("://") == std::string::npos && !g_str_has_prefix(text.c_str(), "mailto:") ? "https://" + text : text;
        }

        std::string ExpandHome(const std::string& path)
        {
            if (path.empty() || path[0] != '~')
            {
                return path;
            }
            g_autofree char* expanded = g_build_filename(g_get_home_dir(), path.c_str() + 1, nullptr);
            return expanded;
        }

        bool IsMovementKey(guint lower)
        {
            switch (lower)
            {
                case GDK_KEY_w:
                case GDK_KEY_a:
                case GDK_KEY_s:
                case GDK_KEY_d:
                case GDK_KEY_q:
                case GDK_KEY_e:
                case GDK_KEY_space:
                case GDK_KEY_c:
                case GDK_KEY_Shift_L:
                case GDK_KEY_Shift_R:
                    return true;
                default:
                    return false;
            }
        }

        App* Self(gpointer data)
        {
            return static_cast<App*>(data);
        }
    }

    App::App(GtkApplication* application, Options options)
        : m_options{std::move(options)}
        , m_config{Config::Load()}
        , m_world{m_config.world}
        , m_commands{m_config.terminal}
        , m_clockStart{g_get_monotonic_time()}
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
        m_landscape.SetTheme(m_dark);

        Window::Callbacks callbacks;
        callbacks.realize = [this](bool useEs) {
            m_renderer.Realize(useEs, m_options.windowed);
            m_scene.Upload(m_renderer);
            m_landscape.Upload(m_renderer);
            m_realized = true;
            m_landKeyRequested.clear();
            SyncLandLabels();
        };
        callbacks.unrealize = [this]() {
            m_realized = false;
            m_renderer.Unrealize();
        };
        callbacks.resize = [this](int, int) { Invalidate(); };
        callbacks.render = [this](int width, int height) { Render(width, height); };
        callbacks.motion = [this](double x, double y) {
            if (m_busy || m_dragIndex >= 0)
            {
                return;
            }
            const Ray ray = RayAt(x, y);
            const int index = m_scene.PickEntry(ray);
            SetHover(index);
            SetLandHover(index < 0 && InWorld() ? m_landscape.Pick(ray) : std::nullopt);
        };
        callbacks.leave = [this]() {
            SetHover(-1);
            SetLandHover(std::nullopt);
        };
        callbacks.click = [this](double x, double y) { OnClick(x, y); };
        callbacks.doubleClick = [this](double x, double y) {
            if (!m_busy)
            {
                Activate(m_scene.PickEntry(RayAt(x, y)));
            }
        };
        callbacks.contextMenu = [this](double x, double y) { OnContextMenu(x, y); };
        callbacks.back = [this]() { Up(); };
        callbacks.dragBegin = [this](int button, double x, double y) { OnDragBegin(button, x, y); };
        callbacks.drag = [this](int button, double x, double y, double dx, double dy) { OnDrag(button, x, y, dx, dy); };
        callbacks.dragEnd = [this](int) { OnDragEnd(); };
        callbacks.scroll = [this](double steps) {
            if (!m_busy && !m_camera.Walking())
            {
                SetHover(-1);
                m_camera.Zoom(static_cast<float>(steps));
                Animate();
            }
        };
        callbacks.key = [this](guint keyval, GdkModifierType state) { return OnKey(keyval, state); };
        callbacks.keyReleased = [this](guint keyval) { OnKeyReleased(keyval); };
        callbacks.focusLost = [this]() {
            m_held.clear();
            UpdateGlide();
        };
        callbacks.drop = [this](double x, double y, const std::vector<std::string>& items) { return OnDrop(x, y, items); };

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
            {"edit", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->EditObject(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"remove", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->RemoveObject(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"add-file", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->AddFiles(false); }, nullptr, nullptr, nullptr, {}},
            {"add-folder", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->AddFiles(true); }, nullptr, nullptr, nullptr, {}},
            {"add-url", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->AddUrl(); }, nullptr, nullptr, nullptr, {}},
            {"add-command", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->AddCommand(); }, nullptr, nullptr, nullptr, {}},
            {"add-to-world", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->PinToWorld(Self(data)->m_menuUri); }, nullptr, nullptr, nullptr, {}},
            {"walk", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->ToggleWalk(); }, nullptr, nullptr, nullptr, {}},
            {"go-to", +[](GSimpleAction*, GVariant*, gpointer data) { Self(data)->GoToLocation(); }, nullptr, nullptr, nullptr, {}},
        };
        GSimpleActionGroup* group = g_simple_action_group_new();
        g_action_map_add_action_entries(G_ACTION_MAP(group), actions, G_N_ELEMENTS(actions), this);
        gtk_widget_insert_action_group(GTK_WIDGET(m_window->Gtk()), "scene", G_ACTION_GROUP(group));
        g_object_unref(group);

        m_commands.SetChanged([this](const std::string&) {
            UpdateMarks();
            CommandTimer();
            const int hovered = m_scene.Hovered();
            if (hovered >= 0 && m_scene.Entries()[hovered].kind == Kind::Command && !m_cardTimer)
            {
                ShowCard(hovered);
            }
        });
        if (m_config.telemetry)
        {
            m_monitor.Start([this](const SystemSnapshot& snapshot) {
                m_landscape.SetSnapshot(snapshot, Clock());
                Ambient();
            });
        }

        m_stack.push_back({WorldUri, "World"});
        if (m_world.Load())
        {
            Show(Mode::Start);
        }
        else
        {
            SeedWorld();
        }
    }

    App::~App()
    {
        CancelCard();
        if (m_tick)
        {
            gtk_widget_remove_tick_callback(m_window->Area(), m_tick);
        }
        for (guint* source : {&m_ambientTimer, &m_commandTimer})
        {
            if (*source)
            {
                g_source_remove(*source);
                *source = 0;
            }
        }
        if (m_interfaceSettings)
        {
            g_signal_handlers_disconnect_by_data(m_interfaceSettings, this);
            g_object_unref(m_interfaceSettings);
        }
        m_window.reset();
    }

    // ----- Navigation -----

    void App::SeedWorld()
    {
        // First run: the configured folder (the desktop) becomes the world,
        // arranged the way the grid would have shown it.
        g_autoptr(GFile) root = g_file_new_for_path(m_config.root.c_str());
        g_autofree char* rootUri = g_file_get_uri(root);
        m_fs.List(rootUri, m_config.showHidden, m_config.maxItems, [this](std::shared_ptr<Listing> listing, const std::string& error) {
            if (listing)
            {
                std::vector<Entry> entries = std::move(listing->entries);
                SortEntries(entries);
                const Layout layout = ComputeLayout(entries);
                for (const Item& item : layout.items)
                {
                    WorldObject object;
                    object.type = ObjectType::Path;
                    object.target = entries[item.index].uri;
                    object.x = item.x;
                    object.z = item.z;
                    m_world.Add(std::move(object));
                }
                std::cout << "seeded the world with " << entries.size() << " items from " << m_config.root << std::endl;
            }
            else
            {
                std::cerr << "cannot seed the world from " << m_config.root << ": " << error << std::endl;
            }
            m_world.SaveNow();
            Show(Mode::Start);
        });
    }

    void App::Show(Mode mode, const std::string& focusUri)
    {
        if (InWorld())
        {
            ShowWorld(mode, focusUri);
            return;
        }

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
                // The folder vanished (deleted or unmounted) or cannot be read;
                // fall back to its parent.
                if (m_stack.size() > 1)
                {
                    m_stack.pop_back();
                    Show(Mode::Up, uri);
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

            std::vector<Entry> entries = std::move(listing->entries);
            SortEntries(entries);
            // The way back out stands first, at the start of the grid.
            const std::vector<Folder> up = ParentStack(m_stack, g_get_home_dir());
            Entry door;
            door.name = "↑ " + up.back().name;
            door.uri = up.back().uri;
            door.kind = Kind::Folder;
            door.parentDoor = true;
            entries.insert(entries.begin(), std::move(door));
            Present(std::move(entries), nullptr, mode, focusUri, generation);

            m_fs.Watch(uri, [this](const std::string& changed) {
                if (!m_busy && changed == m_stack.back().uri)
                {
                    Show(Mode::Refresh);
                }
            });
        });
    }

    void App::ShowWorld(Mode mode, const std::string& focusUri)
    {
        const unsigned generation = ++m_generation;
        m_fs.Unwatch();

        std::vector<WorldObject> objects = m_world.Objects();
        std::vector<std::string> uris;
        for (const WorldObject& object : objects)
        {
            if (object.type == ObjectType::Path)
            {
                uris.push_back(object.target);
            }
        }
        m_fs.Stat(std::move(uris), [this, generation, mode, focusUri, objects = std::move(objects)](std::vector<Entry> stats) {
            if (generation != m_generation || !InWorld())
            {
                return;
            }
            std::vector<Entry> entries;
            std::vector<std::pair<float, float>> positions;
            size_t next = 0;
            for (const WorldObject& object : objects)
            {
                Entry entry;
                switch (object.type)
                {
                    case ObjectType::Path:
                        entry = std::move(stats[next++]);
                        break;
                    case ObjectType::Url:
                        entry.name = HostOf(object.target);
                        entry.kind = Kind::Link;
                        break;
                    case ObjectType::Command:
                        entry.kind = Kind::Command;
                        break;
                }
                // Objects are known by what they point at: the file or the address.
                entry.uri = object.type == ObjectType::Command ? CommandScheme + object.id : object.target;
                entry.id = object.id;
                if (!object.name.empty())
                {
                    entry.name = object.name;
                }
                entries.push_back(std::move(entry));
                positions.emplace_back(object.x, object.z);
            }
            const Layout layout = PlacedLayout(entries, positions);
            Present(std::move(entries), &layout, mode, focusUri, generation);
        });
    }

    void App::Present(std::vector<Entry> entries, const Layout* placed, Mode mode, const std::string& focusUri, unsigned generation)
    {
        std::set<std::string> appearing;
        std::string selectedUri = focusUri;
        if (mode == Mode::Refresh)
        {
            std::set<std::string> previous;
            for (const Entry& entry : m_scene.Entries())
            {
                previous.insert(entry.uri);
            }
            for (const Entry& entry : entries)
            {
                if (!previous.count(entry.uri))
                {
                    appearing.insert(entry.uri);
                }
            }
            if (selectedUri.empty())
            {
                selectedUri = SelectedUri();
            }
        }

        // Launchers' themed icons become files the thumbnail loader can read.
        GtkIconTheme* theme = gtk_icon_theme_get_for_display(gtk_widget_get_display(m_window->Area()));
        for (Entry& entry : entries)
        {
            if (!entry.thumb.empty() || entry.icon.empty())
            {
                continue;
            }
            g_autoptr(GIcon) icon = g_icon_new_for_string(entry.icon.c_str(), nullptr);
            if (icon == nullptr)
            {
                continue;
            }
            g_autoptr(GtkIconPaintable) paintable =
                gtk_icon_theme_lookup_by_gicon(theme, icon, IconSize, 1, GTK_TEXT_DIR_NONE, static_cast<GtkIconLookupFlags>(0));
            g_autoptr(GFile) file = paintable ? gtk_icon_paintable_get_file(paintable) : nullptr;
            g_autofree char* path = file ? g_file_get_path(file) : nullptr;
            if (path != nullptr)
            {
                entry.thumb = path;
            }
        }

        CancelCard();
        m_scene.SetEntries(std::move(entries), appearing, mode != Mode::Refresh, placed);
        m_scene.SetTheme(m_dark);
        m_scene.SetHighlight(-1, m_scene.IndexOf(selectedUri));
        m_scene.Upload(m_renderer);

        std::vector<Obstacle> obstacles;
        for (const Item& item : m_scene.GetLayout().items)
        {
            obstacles.push_back({item.x, item.z, item.footprint / 2, item.top});
        }
        m_camera.SetObstacles(std::move(obstacles));
        m_landscape.SetArea(InWorld() ? &m_scene.GetLayout() : nullptr);
        UpdateMarks();

        std::vector<std::string> crumbs;
        for (const Folder& folder : m_stack)
        {
            crumbs.push_back(folder.name);
        }
        const std::string note = InWorld() ? "Right-click the floor to add files, links and commands" : "This folder is empty";
        RasterizeText(m_scene.TextRequests(crumbs, note), [this, generation, count = crumbs.size()](std::shared_ptr<TextImage> image) {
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
            if (m_camera.Walking())
            {
                m_camera.PlaceWalker(m_scene.GetLayout());
            }
            m_camera.FlyTo(home, mode == Mode::Start ? 0.9f : 0.42f, [this]() { m_busy = false; });
        }
        Animate();
        Ambient();
        Invalidate();
    }

    void App::Enter(int index)
    {
        const auto& entries = m_scene.Entries();
        if (m_busy || index < 0 || index >= static_cast<int>(entries.size()) || entries[index].kind != Kind::Folder)
        {
            return;
        }
        if (entries[index].parentDoor)
        {
            Up();
            return;
        }
        m_busy = true;
        SetHover(-1);
        // From the world, a folder opens with its real ancestors in the breadcrumb.
        std::vector<Folder> next = m_stack;
        if (InWorld())
        {
            next = StackFor(entries[index].uri, entries[index].name);
        }
        else
        {
            next.push_back({entries[index].uri, entries[index].name});
        }
        if (m_camera.Walking())
        {
            // Walking, you step straight through the door.
            m_stack = std::move(next);
            Show(Mode::Enter);
            return;
        }
        const Vec3 anchor = m_scene.Anchor(index);
        CameraPose to = m_camera.pose;
        to.target = {anchor.x, 0, anchor.z};
        to.radius = std::max(Camera::MinRadius, m_camera.pose.radius * 0.3f);
        m_camera.FlyTo(to, 0.32f, [this, next]() {
            m_stack = next;
            Show(Mode::Enter);
        });
        Animate();
    }

    void App::Up(int levels)
    {
        if (m_busy || InWorld())
        {
            return;
        }
        levels = std::clamp(levels, 1, static_cast<int>(m_stack.size()) - 1);
        std::vector<Folder> stack = levels == 1 ? ParentStack(m_stack, g_get_home_dir()) : std::vector<Folder>(m_stack.begin(), m_stack.end() - levels);
        // Coming back out, the folder just left stays selected.
        const std::string leaving = levels == 1 ? m_stack.back().uri : m_stack[stack.size()].uri;
        GoTo(std::move(stack), Mode::Up, leaving);
    }

    void App::GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri)
    {
        m_busy = true;
        SetHover(-1);
        const bool up = mode == Mode::Up;
        CameraPose to = m_camera.pose;
        to.radius = up ? std::min(Camera::MaxRadius, m_camera.pose.radius * 1.5f) : std::max(Camera::MinRadius, m_camera.pose.radius * 0.3f);
        m_camera.FlyTo(to, up ? 0.24f : 0.32f, [this, stack = std::move(stack), mode, focusUri]() {
            m_stack = stack;
            Show(mode, focusUri);
        });
        Animate();
    }

    std::vector<Folder> App::StackFor(const std::string& uri, const std::string& name) const
    {
        std::vector<Folder> stack{m_stack.front()};
        for (Folder& folder : AncestorChain(uri, name, g_get_home_dir()))
        {
            stack.push_back(std::move(folder));
        }
        return stack;
    }

    void App::GoToLocation(const std::string& retry)
    {
        // Relative paths start from where we are: the folder, or Home in the world.
        g_autoptr(GFile) here = InWorld() ? g_file_new_for_path(g_get_home_dir()) : g_file_new_for_uri(m_stack.back().uri.c_str());
        g_autofree char* herePath = g_file_get_path(here);
        const std::string cwd = herePath ? herePath : g_get_home_dir();
        std::string initial = retry;
        if (initial.empty())
        {
            g_autofree char* parseName = g_file_get_parse_name(here);
            initial = parseName;
            if (initial.empty() || initial.back() != '/')
            {
                initial += '/';
            }
        }
        AskForLocation(m_window->Gtk(), retry.empty() ? "Go to Folder" : "No Such Folder", initial, cwd,
            [this, cwd](std::optional<std::string> typed) {
                if (!typed || m_busy)
                {
                    return;
                }
                g_autoptr(GFile) file = g_file_new_for_commandline_arg_and_cwd(ExpandHome(*typed).c_str(), cwd.c_str());
                g_autofree char* uri = g_file_get_uri(file);
                m_fs.Stat({uri}, [this, typed = *typed, target = std::string(uri)](std::vector<Entry> entries) {
                    if (entries.empty() || entries.front().missing)
                    {
                        std::cerr << "no such folder: " << typed << std::endl;
                        GoToLocation(typed);
                        return;
                    }
                    if (m_busy)
                    {
                        return;
                    }
                    // A file opens its folder with the file selected.
                    std::string folderUri = target;
                    std::string focus;
                    if (entries.front().kind != Kind::Folder)
                    {
                        g_autoptr(GFile) file = g_file_new_for_uri(target.c_str());
                        g_autoptr(GFile) parent = g_file_get_parent(file);
                        g_autofree char* parentUri = parent ? g_file_get_uri(parent) : nullptr;
                        if (parentUri == nullptr)
                        {
                            return;
                        }
                        folderUri = parentUri;
                        focus = target;
                    }
                    GoTo(StackFor(folderUri), Mode::Enter, focus);
                });
            });
    }

    bool App::IsDoor(const std::string& uri) const
    {
        const int index = m_scene.IndexOf(uri);
        return index >= 0 && m_scene.Entries()[index].parentDoor;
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

    // The landscape's water, pulses and heartbeats run on a capped timer of
    // their own, and only while something is actually moving.
    void App::Ambient()
    {
        if (m_paused || m_ambientTimer || !m_window)
        {
            return;
        }
        m_ambientInterval = m_landscape.FrameIntervalMs(Clock());
        m_ambientTimer = g_timeout_add(m_ambientInterval, &App::OnAmbient, this);
    }

    gboolean App::OnAmbient(gpointer data)
    {
        auto* self = Self(data);
        const float now = self->Clock();
        const bool more = self->m_landscape.Step(now, self->m_renderer);
        self->SyncLandLabels();
        self->Invalidate();
        if (!more || self->m_landscape.FrameIntervalMs(now) != self->m_ambientInterval)
        {
            // Stop, or start again at the new pace.
            self->m_ambientTimer = 0;
            if (more)
            {
                self->Ambient();
            }
            return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
    }

    float App::Clock()
    {
        double seconds = (g_get_monotonic_time() - m_clockStart) / 1e6;
        if (seconds > ClockSpan)
        {
            // Floats lose precision as the clock grows; shift everything back.
            m_clockStart += static_cast<gint64>(ClockSpan * 1e6);
            m_landscape.Rebase(static_cast<float>(ClockSpan));
            seconds -= ClockSpan;
        }
        return static_cast<float>(seconds);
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
        const Mat4 view = m_camera.View();
        FrameParams frame{m_camera.Projection(aspect) * view, m_camera.Position(), &PaletteFor(m_dark), m_camera.FogStart(),
            m_camera.FogEnd(), m_landscape.Horizon(), m_landscape.Zenith(), Clock()};
        if (!m_landscape.Signs().empty())
        {
            // Signs turn to the camera and make room for each other on screen;
            // the view's rows are the camera's right and up.
            m_renderer.SetLandSigns(LayoutSigns(m_landscape.Signs(), frame.viewProj, frame.eye, {view.m[0], view.m[4], view.m[8]},
                {view.m[1], view.m[5], view.m[9]}));
        }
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
            m_landHover.reset();
            m_cardTimer = g_timeout_add_once(CardDelayMs, [](gpointer data) {
                auto* self = Self(data);
                self->m_cardTimer = 0;
                self->ShowCard(self->m_scene.Hovered());
            }, this);
        }
        Animate();
    }

    void App::SetLandHover(std::optional<LandPick> pick)
    {
        const bool same = pick.has_value() == m_landHover.has_value() && (!pick || pick->title == m_landHover->title);
        m_landHover = std::move(pick);
        if (same)
        {
            return;
        }
        if (m_scene.Hovered() >= 0)
        {
            return;
        }
        CancelCard();
        if (m_landHover)
        {
            m_cardTimer = g_timeout_add_once(CardDelayMs, [](gpointer data) {
                auto* self = Self(data);
                self->m_cardTimer = 0;
                if (self->m_landHover && !self->m_busy)
                {
                    const Vec3 ndc = self->ViewProjection().Project(self->m_landHover->anchor + Vec3{0, 0.25f, 0});
                    self->m_window->ShowCard(self->m_landHover->title, self->m_landHover->detail, (ndc.x * 0.5 + 0.5) * self->m_window->Width(),
                        (0.5 - ndc.y * 0.5) * self->m_window->Height());
                }
            }, this);
        }
    }

    std::string App::Describe(const Entry& entry) const
    {
        if (entry.parentDoor)
        {
            if (entry.uri == WorldUri)
            {
                return "Back to the world";
            }
            g_autoptr(GFile) file = g_file_new_for_uri(entry.uri.c_str());
            g_autofree char* name = g_file_get_parse_name(file);
            return std::string("Up to ") + name;
        }
        if (entry.kind == Kind::Link)
        {
            return entry.uri;
        }
        if (entry.kind == Kind::Command)
        {
            const WorldObject* object = m_world.Find(entry.id);
            std::string text = object ? object->command : "";
            const CommandState* state = m_commands.State(entry.id);
            if (state == nullptr)
            {
                return text + "\nDouble-click to run it in a terminal";
            }
            const double now = g_get_real_time() / 1e6;
            switch (state->status)
            {
                case CommandState::Status::Starting:
                    text += "\nStarting in a terminal…";
                    break;
                case CommandState::Status::Running:
                    text += "\nRunning for " + FormatDuration(now - state->startedAt / 1e6) + " · " + FormatSize(state->memoryBytes) + " · " +
                        std::to_string(static_cast<int>(state->cpuPercent)) + "% CPU · " + std::to_string(state->processes) +
                        (state->processes == 1 ? " process" : " processes");
                    break;
                case CommandState::Status::Exited:
                    text += "\nExited with " + std::to_string(state->exitCode) + ", " + FormatDuration(now - state->endedAt / 1e6) + " ago";
                    break;
                case CommandState::Status::Closed:
                    text += "\nTerminal closed " + FormatDuration(now - state->endedAt / 1e6) + " ago";
                    break;
            }
            return text;
        }
        if (entry.missing)
        {
            g_autoptr(GFile) file = g_file_new_for_uri(entry.uri.c_str());
            g_autofree char* path = g_file_get_path(file);
            return std::string("Missing: ") + (path ? path : entry.uri.c_str());
        }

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
        std::string text = when.empty() ? head : head + "  ·  " + when;
        if (!entry.symlinkTarget.empty())
        {
            text += "\nLinks to " + entry.symlinkTarget;
        }
        return text;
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
        if (m_busy || m_dragMoved)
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
        const int index = m_scene.PickEntry(ray);
        Select(index);
        if (index < 0 && !m_options.windowed)
        {
            ShowDesktop();
        }
    }

    // Clicking the bare floor clears the way, like clicking a wallpaper: the
    // GNOME Shell extension minimizes the workspace's windows (a Wayland
    // client cannot do that itself).
    void App::ShowDesktop()
    {
        g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (bus == nullptr)
        {
            return;
        }
        g_dbus_connection_call(bus, ShellBusName, ShellPath, ShellInterface, "ShowDesktop", nullptr, nullptr,
            G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer) {
                g_autoptr(GError) error = nullptr;
                g_autoptr(GVariant) ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
                if (error)
                {
                    std::cerr << "show desktop failed (is the extension enabled?): " << error->message << std::endl;
                }
            },
            nullptr);
    }

    void App::OnContextMenu(double x, double y)
    {
        if (m_busy)
        {
            return;
        }
        CancelCard();
        const Ray ray = RayAt(x, y);
        const int index = m_scene.PickEntry(ray);
        Select(index);
        m_menuPoint = m_scene.PickFloor(ray);
        MenuContext context{index >= 0, false, m_stack.size() > 1};
        context.inWorld = InWorld();
        context.walking = m_camera.Walking();
        if (index >= 0)
        {
            const Entry& entry = m_scene.Entries()[index];
            m_menuUri = entry.uri;
            context.isFolder = entry.kind == Kind::Folder;
            context.isUrl = entry.kind == Kind::Link;
            context.isCommand = entry.kind == Kind::Command;
            context.isDoor = entry.parentDoor;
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
        const guint lower = gdk_keyval_to_lower(keyval);
        if (!ctrl && !(state & GDK_ALT_MASK) && IsMovementKey(lower))
        {
            m_held.insert(lower);
            UpdateGlide();
            return true;
        }
        switch (keyval)
        {
            case GDK_KEY_Tab:
                ToggleWalk();
                return true;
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
                    if (InWorld())
                    {
                        RemoveObject(selected);
                    }
                    else
                    {
                        TrashEntry(selected);
                    }
                }
                return true;
            case GDK_KEY_F2:
                if (!selected.empty())
                {
                    if (InWorld())
                    {
                        EditObject(selected);
                    }
                    else
                    {
                        RenameEntry(selected);
                    }
                }
                return true;
            case GDK_KEY_F5:
                Refresh();
                return true;
            case GDK_KEY_Escape:
                if (m_camera.Walking())
                {
                    ToggleWalk();
                }
                else
                {
                    Select(-1);
                }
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
        if (ctrl && !shift && lower == GDK_KEY_l)
        {
            GoToLocation();
            return true;
        }
        return false;
    }

    void App::OnKeyReleased(guint keyval)
    {
        if (m_held.erase(gdk_keyval_to_lower(keyval)))
        {
            UpdateGlide();
        }
    }

    void App::UpdateGlide()
    {
        auto held = [this](guint key) { return m_held.count(key) ? 1.0f : 0.0f; };
        const float forward = held(GDK_KEY_w) - held(GDK_KEY_s);
        const float strafe = held(GDK_KEY_d) - held(GDK_KEY_a);
        const float turn = held(GDK_KEY_e) - held(GDK_KEY_q);
        const float rise = held(GDK_KEY_space) - held(GDK_KEY_c);
        const bool fast = m_held.count(GDK_KEY_Shift_L) || m_held.count(GDK_KEY_Shift_R);
        m_camera.SetGlide(forward, strafe, turn, rise, fast);
        if (forward != 0 || strafe != 0 || turn != 0 || rise != 0)
        {
            CancelCard();
        }
        Animate();
    }

    void App::ToggleWalk()
    {
        if (m_busy)
        {
            return;
        }
        m_camera.SetWalking(!m_camera.Walking());
        std::cout << (m_camera.Walking() ? "walking" : "orbiting") << std::endl;
        SetHover(-1);
        Animate();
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
        const Layout& layout = m_scene.GetLayout();
        if (layout.cols > 0)
        {
            const int cols = layout.cols;
            const int step = keyval == GDK_KEY_Left ? -1 : keyval == GDK_KEY_Right ? 1 : keyval == GDK_KEY_Up ? -cols : cols;
            const int next = selected + step;
            if (next >= 0 && next < count)
            {
                Select(next);
            }
            return;
        }
        // Placed objects: the nearest one that way, favoring straight lines.
        const float dx = keyval == GDK_KEY_Left ? -1.0f : keyval == GDK_KEY_Right ? 1.0f : 0.0f;
        const float dz = keyval == GDK_KEY_Up ? -1.0f : keyval == GDK_KEY_Down ? 1.0f : 0.0f;
        const Item& from = layout.items[selected];
        int best = -1;
        float bestScore = 1e30f;
        for (const Item& item : layout.items)
        {
            const float ox = item.x - from.x, oz = item.z - from.z;
            const float along = ox * dx + oz * dz;
            if (item.index == selected || along <= 0.1f)
            {
                continue;
            }
            const float score = along + std::fabs(ox * dz - oz * dx) * 2.5f;
            if (score < bestScore)
            {
                bestScore = score;
                best = item.index;
            }
        }
        if (best >= 0)
        {
            Select(best);
        }
    }

    void App::OnDragBegin(int button, double x, double y)
    {
        m_dragIndex = -1;
        m_dragMoved = false;
        if (button != 1 || m_busy || !InWorld() || m_camera.Walking())
        {
            return;
        }
        // A drag that starts on an object moves it; one on the floor orbits.
        const Ray ray = RayAt(x, y);
        const int index = m_scene.PickEntry(ray);
        const auto floor = m_scene.PickFloor(ray);
        if (index >= 0 && floor)
        {
            const Item& item = m_scene.GetLayout().items[index];
            m_dragIndex = index;
            m_dragOffsetX = item.x - floor->x;
            m_dragOffsetZ = item.z - floor->z;
            m_dragStartX = x;
            m_dragStartY = y;
        }
    }

    void App::OnDrag(int button, double x, double y, double dx, double dy)
    {
        if (m_busy)
        {
            return;
        }
        if (m_dragIndex >= 0)
        {
            // A little jitter while clicking is still a click.
            if (!m_dragMoved && std::hypot(x - m_dragStartX, y - m_dragStartY) < MoveThreshold)
            {
                return;
            }
            if (const auto floor = m_scene.PickFloor(RayAt(x, y)))
            {
                if (!m_dragMoved)
                {
                    CancelCard();
                    Select(m_dragIndex);
                }
                m_dragMoved = true;
                m_scene.MoveEntry(m_dragIndex, floor->x + m_dragOffsetX, floor->z + m_dragOffsetZ, m_renderer);
                const Entry& entry = m_scene.Entries()[m_dragIndex];
                if (entry.kind == Kind::Command || !entry.symlinkTarget.empty())
                {
                    UpdateMarks();
                }
                Invalidate();
            }
            return;
        }
        SetHover(-1);
        if (button == 1 && m_camera.Walking())
        {
            m_camera.Look(static_cast<float>(dx), static_cast<float>(dy));
        }
        else if (button == 1)
        {
            m_camera.Orbit(static_cast<float>(dx), static_cast<float>(dy));
        }
        else if (!m_camera.Walking())
        {
            m_camera.Pan(static_cast<float>(dx), static_cast<float>(dy));
        }
        Animate();
    }

    void App::OnDragEnd()
    {
        if (m_dragIndex >= 0 && m_dragMoved)
        {
            const Item& item = m_scene.GetLayout().items[m_dragIndex];
            const float x = std::round(item.x / Snap) * Snap;
            const float z = std::round(item.z / Snap) * Snap;
            m_scene.MoveEntry(m_dragIndex, x, z, m_renderer);
            m_world.Move(m_scene.Entries()[m_dragIndex].id, x, z);
            std::vector<Obstacle> obstacles;
            for (const Item& placed : m_scene.GetLayout().items)
            {
                obstacles.push_back({placed.x, placed.z, placed.footprint / 2, placed.top});
            }
            m_camera.SetObstacles(std::move(obstacles));
            UpdateMarks();
            Invalidate();
            // The release that ends a move must not also count as a click.
            g_idle_add_once([](gpointer data) { Self(data)->m_dragMoved = false; }, this);
        }
        else
        {
            m_dragMoved = false;
        }
        m_dragIndex = -1;
    }

    bool App::OnDrop(double x, double y, const std::vector<std::string>& items)
    {
        if (!InWorld() || m_busy)
        {
            return false;
        }
        std::vector<WorldObject> objects;
        for (const std::string& item : items)
        {
            WorldObject object;
            if (g_str_has_prefix(item.c_str(), "file://"))
            {
                object.target = item;
            }
            else if (g_path_is_absolute(item.c_str()))
            {
                g_autoptr(GFile) file = g_file_new_for_path(item.c_str());
                g_autofree char* uri = g_file_get_uri(file);
                object.target = uri;
            }
            else if (item.find("://") != std::string::npos)
            {
                object.type = ObjectType::Url;
                object.target = item;
            }
            else
            {
                continue;
            }
            objects.push_back(std::move(object));
        }
        if (objects.empty())
        {
            return false;
        }
        AddObjects(std::move(objects), m_scene.PickFloor(RayAt(x, y)));
        return true;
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
        if (index >= 0 && m_scene.Entries()[index].kind == Kind::Command)
        {
            RunCommand(m_scene.Entries()[index].id);
            return;
        }
        if (uri == WorldUri)
        {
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
        // In the world, objects are removed, never their files trashed.
        if (InWorld() || IsDoor(uri))
        {
            return;
        }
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
        if (index < 0 || InWorld() || m_scene.Entries()[index].parentDoor)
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
        if (InWorld())
        {
            return;
        }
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
        if (const WorldObject* object = ObjectFor(target); object && object->type != ObjectType::Path)
        {
            CopyToClipboard(m_window->Area(), object->type == ObjectType::Command ? object->command : object->target);
            return;
        }
        if (target == WorldUri)
        {
            return;
        }
        g_autoptr(GFile) file = g_file_new_for_uri(target.c_str());
        g_autofree char* path = g_file_get_path(file);
        CopyToClipboard(m_window->Area(), path ? path : target);
    }

    void App::ShowInFiles(const std::string& uri, bool open)
    {
        const std::string target = uri.empty() ? m_stack.back().uri : uri;
        if (target == WorldUri || g_str_has_prefix(target.c_str(), CommandScheme))
        {
            return;
        }
        m_fs.ShowInFileManager(target, open, [](const std::string& error) {
            if (!error.empty())
            {
                std::cerr << "show in files failed: " << error << std::endl;
            }
        });
    }

    // ----- World actions -----

    const WorldObject* App::ObjectFor(const std::string& uri) const
    {
        const int index = InWorld() ? m_scene.IndexOf(uri) : -1;
        return index >= 0 ? m_world.Find(m_scene.Entries()[index].id) : nullptr;
    }

    void App::AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near)
    {
        auto [x, z] = near ? std::pair{near->x, near->z} : m_world.Frontier();
        std::string focus;
        for (WorldObject& object : objects)
        {
            // Pointing at something already in the world just selects it.
            if (const WorldObject* existing = object.type == ObjectType::Command ? nullptr : m_world.FindTarget(object.target))
            {
                focus = existing->target;
                continue;
            }
            std::tie(object.x, object.z) = m_world.FreeSpot(std::round(x / Snap) * Snap, std::round(z / Snap) * Snap);
            const std::string target = object.target;
            const std::string id = m_world.Add(std::move(object));
            focus = target.empty() ? CommandScheme + id : target;
        }
        if (InWorld())
        {
            Show(Mode::Refresh, focus);
        }
    }

    void App::AddFiles(bool folders)
    {
        struct Pending
        {
            App* self;
            std::optional<Vec3> near;
            bool folders;
        };
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, folders ? "Add Folders to the World" : "Add Files to the World");
        gtk_file_dialog_set_accept_label(dialog, "_Add");
        auto done = [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<Pending> pending{static_cast<Pending*>(data)};
            GtkFileDialog* dialog = GTK_FILE_DIALOG(source);
            g_autoptr(GListModel) files = pending->folders ? gtk_file_dialog_select_multiple_folders_finish(dialog, result, nullptr)
                                                           : gtk_file_dialog_open_multiple_finish(dialog, result, nullptr);
            if (files == nullptr)
            {
                return;
            }
            std::vector<WorldObject> objects;
            for (guint i = 0; i < g_list_model_get_n_items(files); ++i)
            {
                g_autoptr(GFile) file = G_FILE(g_list_model_get_item(files, i));
                g_autofree char* uri = g_file_get_uri(file);
                WorldObject object;
                object.target = uri;
                objects.push_back(std::move(object));
            }
            pending->self->AddObjects(std::move(objects), pending->near);
        };
        auto* pending = new Pending{this, m_menuPoint, folders};
        if (folders)
        {
            gtk_file_dialog_select_multiple_folders(dialog, m_window->Gtk(), nullptr, done, pending);
        }
        else
        {
            gtk_file_dialog_open_multiple(dialog, m_window->Gtk(), nullptr, done, pending);
        }
        g_object_unref(dialog);
    }

    void App::AddUrl()
    {
        const auto near = m_menuPoint;
        AskForFields(m_window->Gtk(), "Add Web Link", "_Add",
            {{"_Address", "", "https://example.com", true}, {"_Name", "", "Optional; the site's name by default", false}},
            [this, near](std::optional<std::vector<std::string>> values) {
                if (!values)
                {
                    return;
                }
                WorldObject object;
                object.type = ObjectType::Url;
                object.target = NormalizeUrl((*values)[0]);
                object.name = (*values)[1];
                AddObjects({std::move(object)}, near);
            });
    }

    void App::AddCommand()
    {
        const auto near = m_menuPoint;
        AskForFields(m_window->Gtk(), "Add Command", "_Add",
            {{"_Name", "", "yolo", true}, {"_Command", "", "What to run, as you would type it in a terminal", true},
                {"_Folder", "", "Where to run it; your home folder by default", false}},
            [this, near](std::optional<std::vector<std::string>> values) {
                if (!values)
                {
                    return;
                }
                WorldObject object;
                object.type = ObjectType::Command;
                object.name = (*values)[0];
                object.command = (*values)[1];
                object.cwd = (*values)[2];
                AddObjects({std::move(object)}, near);
            });
    }

    void App::EditObject(const std::string& uri)
    {
        const WorldObject* found = ObjectFor(uri);
        if (found == nullptr)
        {
            return;
        }
        const WorldObject object = *found;
        const int index = m_scene.IndexOf(uri);
        const std::string shown = index >= 0 ? m_scene.Entries()[index].name : object.name;
        auto save = [this](const WorldObject& edited) {
            m_world.Update(edited);
            Show(Mode::Refresh, edited.type == ObjectType::Command ? CommandScheme + edited.id : edited.target);
        };
        switch (object.type)
        {
            case ObjectType::Path:
                AskForName(m_window->Gtk(), "Rename Label", "_Rename", shown, false, [object, save](std::optional<std::string> name) {
                    if (name)
                    {
                        WorldObject edited = object;
                        edited.name = *name;
                        save(edited);
                    }
                });
                break;
            case ObjectType::Url:
                AskForFields(m_window->Gtk(), "Edit Web Link", "_Save",
                    {{"_Address", object.target, "https://example.com", true}, {"_Name", object.name, "Optional; the site's name by default", false}},
                    [object, save](std::optional<std::vector<std::string>> values) {
                        if (values)
                        {
                            WorldObject edited = object;
                            edited.target = NormalizeUrl((*values)[0]);
                            edited.name = (*values)[1];
                            save(edited);
                        }
                    });
                break;
            case ObjectType::Command:
                AskForFields(m_window->Gtk(), "Edit Command", "_Save",
                    {{"_Name", object.name, "yolo", true}, {"_Command", object.command, "What to run, as you would type it in a terminal", true},
                        {"_Folder", object.cwd, "Where to run it; your home folder by default", false}},
                    [object, save](std::optional<std::vector<std::string>> values) {
                        if (values)
                        {
                            WorldObject edited = object;
                            edited.name = (*values)[0];
                            edited.command = (*values)[1];
                            edited.cwd = (*values)[2];
                            save(edited);
                        }
                    });
                break;
        }
    }

    void App::RemoveObject(const std::string& uri)
    {
        // Only the object goes; the file it points at stays where it is.
        if (const WorldObject* object = ObjectFor(uri))
        {
            m_world.Remove(object->id);
            Show(Mode::Refresh);
        }
    }

    void App::PinToWorld(const std::string& uri)
    {
        if (InWorld() || uri.empty() || IsDoor(uri))
        {
            return;
        }
        if (m_world.FindTarget(uri))
        {
            std::cout << uri << " is already in the world" << std::endl;
            return;
        }
        WorldObject object;
        object.target = uri;
        std::tie(object.x, object.z) = m_world.Frontier();
        m_world.Add(std::move(object));
        std::cout << "added " << uri << " to the world" << std::endl;
    }

    void App::RunCommand(const std::string& id)
    {
        const WorldObject* object = m_world.Find(id);
        if (object == nullptr || object->type != ObjectType::Command)
        {
            return;
        }
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        const std::string error = m_commands.Run(id, object->name, object->command, ExpandHome(object->cwd), G_APP_LAUNCH_CONTEXT(context));
        if (error.empty())
        {
            return;
        }
        std::cerr << "cannot run " << object->name << ": " << error << std::endl;
        const int index = m_scene.IndexOf(CommandScheme + id);
        if (index >= 0)
        {
            CancelCard();
            const Vec3 ndc = ViewProjection().Project(m_scene.Anchor(index) + Vec3{0, 0.25f, 0});
            m_window->ShowCard(object->name, error == "already running" ? "Already running in a terminal" : "Cannot run: " + error,
                (ndc.x * 0.5 + 0.5) * m_window->Width(), (0.5 - ndc.y * 0.5) * m_window->Height());
        }
    }

    // ----- Live system and commands -----

    void App::UpdateMarks()
    {
        std::vector<CommandMark> marks;
        std::vector<LinkMark> links;
        if (InWorld())
        {
            const auto& entries = m_scene.Entries();
            const Layout& layout = m_scene.GetLayout();
            for (const Item& item : layout.items)
            {
                const Entry& entry = entries[item.index];
                if (entry.kind == Kind::Command)
                {
                    marks.push_back({entry.id, item.x, item.z});
                }
                if (entry.symlinkTarget.empty() || entry.missing)
                {
                    continue;
                }
                // Resolve where the link points to find the target's object, if placed.
                g_autoptr(GFile) link = g_file_new_for_uri(entry.uri.c_str());
                g_autoptr(GFile) parent = g_file_get_parent(link);
                g_autoptr(GFile) target = g_path_is_absolute(entry.symlinkTarget.c_str()) || !parent
                    ? g_file_new_for_path(entry.symlinkTarget.c_str())
                    : g_file_resolve_relative_path(parent, entry.symlinkTarget.c_str());
                g_autofree char* targetUri = g_file_get_uri(target);
                const int index = m_scene.IndexOf(targetUri);
                if (index >= 0)
                {
                    const Item& to = layout.items[index];
                    links.push_back({item.x, item.z, to.x, to.z});
                }
            }
        }
        m_landscape.SetCommands(std::move(marks), m_commands, Clock());
        m_landscape.SetLinks(std::move(links));
        Ambient();
    }

    void App::SyncLandLabels()
    {
        const std::string key = m_landscape.LabelsKey();
        if (key == m_landKeyRequested || !m_realized)
        {
            return;
        }
        m_landKeyRequested = key;
        RasterizeText(m_landscape.LabelRequests(), [this, key](std::shared_ptr<TextImage> image) {
            // A newer set of labels may be on its way; this one is stale then.
            if (image && key == m_landscape.LabelsKey())
            {
                m_landscape.SetLabelRects(*image, key, m_renderer);
                m_renderer.SetLandAtlas(std::move(image));
                Invalidate();
            }
        });
    }

    // Commands are sampled once a second, and only while one is active.
    void App::CommandTimer()
    {
        if (m_paused || m_commandTimer || !m_commands.AnyActive())
        {
            return;
        }
        m_commandTimer = g_timeout_add_seconds(1, [](gpointer data) -> gboolean {
            auto* self = Self(data);
            self->m_commands.Sample();
            // Uptime ticks in the status line even when nothing else changed.
            self->UpdateMarks();
            if (!self->m_commands.AnyActive() || self->m_paused)
            {
                self->m_commandTimer = 0;
                return G_SOURCE_REMOVE;
            }
            return G_SOURCE_CONTINUE;
        }, this);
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
            m_held.clear();
            m_camera.SetGlide(0, 0, 0, 0, false);
            if (m_tick)
            {
                gtk_widget_remove_tick_callback(m_window->Area(), m_tick);
                m_tick = 0;
            }
            for (guint* source : {&m_ambientTimer, &m_commandTimer})
            {
                if (*source)
                {
                    g_source_remove(*source);
                    *source = 0;
                }
            }
        }
        ApplyRunning();
        if (!paused)
        {
            CommandTimer();
            Animate();
            Ambient();
            Invalidate();
        }
    }

    void App::ApplyRunning()
    {
        if (m_config.telemetry)
        {
            m_monitor.SetRunning(!m_paused);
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
        self->m_landscape.SetTheme(self->m_dark);
        self->Ambient();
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
        if (keyval == GDK_KEY_VoidSymbol)
        {
            return;
        }
        OnKey(keyval, state);
        if (IsMovementKey(gdk_keyval_to_lower(keyval)))
        {
            // Movement keys are held for a moment, then let go.
            struct Hold
            {
                App* self;
                guint keyval;
            };
            g_timeout_add_once(SimulatedHoldMs, [](gpointer data) {
                std::unique_ptr<Hold> hold{static_cast<Hold*>(data)};
                hold->self->OnKeyReleased(hold->keyval);
            }, new Hold{this, keyval});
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
        m_menuPoint.reset();
        gtk_widget_activate_action(GTK_WIDGET(m_window->Gtk()), ("scene." + action).c_str(), nullptr);
    }

    void App::AddToWorld(const std::string& spec)
    {
        g_auto(GStrv) parts = g_strsplit(spec.c_str(), "|", 4);
        const guint count = g_strv_length(parts);
        WorldObject object;
        if (count >= 3 && g_str_equal(parts[0], "url"))
        {
            object.type = ObjectType::Url;
            object.name = parts[1];
            object.target = NormalizeUrl(parts[2]);
        }
        else if (count >= 3 && g_str_equal(parts[0], "command"))
        {
            object.type = ObjectType::Command;
            object.name = parts[1];
            object.command = parts[2];
            object.cwd = count >= 4 ? parts[3] : "";
        }
        else if (count >= 2 && g_str_equal(parts[0], "path"))
        {
            object.target = parts[1];
        }
        else
        {
            return;
        }
        AddObjects({std::move(object)}, std::nullopt);
    }
}
