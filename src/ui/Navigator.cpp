#include "Navigator.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "LiveMarks.h"
#include "Popups.h"
#include "Uris.h"
#include "WorldEntries.h"

#include <algorithm>
#include <iostream>
#include <set>

namespace Gibson
{
    namespace
    {
        // Launcher icons are looked up at the thumbnail tile size.
        constexpr int IconSize = 128;
    }

    Navigator::Navigator(AppContext& app)
        : m_app{app}
    {
    }

    void Navigator::Start()
    {
        m_stack.push_back({WorldUri, "World"});
        if (m_app.world.Load())
        {
            Show(Mode::Start);
        }
        else
        {
            SeedWorld();
        }
    }

    void Navigator::SeedWorld()
    {
        // First run: the configured folder (the desktop) becomes the world,
        // arranged the way the grid would have shown it.
        g_autoptr(GFile) root = g_file_new_for_path(m_app.config.root.c_str());
        g_autofree char* rootUri = g_file_get_uri(root);
        m_app.lister.List(rootUri, m_app.config.showHidden, m_app.config.maxItems, [this](std::shared_ptr<Listing> listing, const std::string& error) {
            if (listing)
            {
                std::vector<Entry> entries = std::move(listing->entries);
                SortEntries(entries, m_app.formats);
                const Layout layout = ComputeLayout(entries, m_app.formats);
                for (const Item& item : layout.items)
                {
                    WorldObject object;
                    object.type = ObjectType::Path;
                    object.target = entries[item.index].uri;
                    object.x = item.x;
                    object.z = item.z;
                    m_app.world.Add(std::move(object));
                }
                std::cout << "seeded the world with " << entries.size() << " items from " << m_app.config.root << std::endl;
            }
            else
            {
                std::cerr << "cannot seed the world from " << m_app.config.root << ": " << error << std::endl;
            }
            m_app.world.SaveNow();
            Show(Mode::Start);
        });
    }

    void Navigator::Show(Mode mode, const std::string& focusUri)
    {
        if (InWorld())
        {
            ShowWorld(mode, focusUri);
            return;
        }

        const unsigned generation = ++m_generation;
        const std::string uri = m_stack.back().uri;

        m_app.lister.List(uri, m_app.config.showHidden, m_app.config.maxItems, [this, generation, mode, focusUri, uri](std::shared_ptr<Listing> listing, const std::string& error) {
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
            SortEntries(entries, m_app.formats);
            // The way back out stands first, at the start of the grid.
            const std::vector<Folder> up = ParentStack(m_stack, g_get_home_dir());
            Entry door;
            door.name = "↑ " + up.back().name;
            door.uri = up.back().uri;
            door.format = m_app.formats.ByName(FormatNames::Gateway);
            entries.insert(entries.begin(), std::move(door));
            Present(std::move(entries), nullptr, mode, focusUri, generation);

            m_app.watcher.Watch(uri, [this](const std::string& changed) {
                if (!m_busy && changed == m_stack.back().uri)
                {
                    Show(Mode::Refresh);
                }
            });
        });
    }

    void Navigator::ShowWorld(Mode mode, const std::string& focusUri)
    {
        const unsigned generation = ++m_generation;
        m_app.watcher.Unwatch();

        std::vector<WorldObject> objects = m_app.world.Objects();
        std::vector<std::string> uris = PathTargets(objects);
        m_app.stats.Stat(std::move(uris), [this, generation, mode, focusUri, objects = std::move(objects)](std::vector<Entry> stats) {
            if (generation != m_generation || !InWorld())
            {
                return;
            }
            WorldEntries world = EntriesForObjects(objects, std::move(stats), m_app.formats);
            // The way up: the folder above the one the world was made from.
            g_autoptr(GFile) root = g_file_new_for_path(m_app.config.root.c_str());
            if (g_autoptr(GFile) parent = g_file_get_parent(root))
            {
                g_autofree char* parentUri = g_file_get_uri(parent);
                const std::vector<Folder> chain = AncestorChain(parentUri, {}, g_get_home_dir());
                AddGateway(world, parentUri, chain.back().name, m_app.formats);
            }
            const Layout layout = PlacedLayout(world.entries, world.positions, m_app.formats);
            Present(std::move(world.entries), &layout, mode, focusUri, generation);
        });
    }

    void Navigator::Present(std::vector<Entry> entries, const Layout* placed, Mode mode, const std::string& focusUri, unsigned generation)
    {
        std::set<std::string> appearing;
        std::string selectedUri = focusUri;
        if (mode == Mode::Refresh)
        {
            appearing = AppearingUris(m_app.scene.Entries(), entries);
            if (selectedUri.empty())
            {
                selectedUri = m_app.highlights->SelectedUri();
            }
        }

        // Launchers' themed icons become files the thumbnail loader can read.
        GtkIconTheme* theme = gtk_icon_theme_get_for_display(gtk_widget_get_display(m_app.window->Area()));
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

        m_app.highlights->CancelCard();
        m_app.scene.SetEntries(std::move(entries), appearing, mode != Mode::Refresh, placed);
        m_app.scene.SetTheme(m_app.dark);
        m_app.scene.SetHighlight(-1, m_app.scene.IndexOf(selectedUri));
        m_app.scene.Upload(m_app.renderer);

        m_app.camera.SetObstacles(ObstaclesFor(m_app.scene.GetLayout()));
        m_app.landscape.SetArea(InWorld() ? &m_app.scene.GetLayout() : nullptr);
        m_app.marks->UpdateMarks();

        std::vector<std::string> crumbs;
        for (const Folder& folder : m_stack)
        {
            crumbs.push_back(folder.name);
        }
        const std::string note = InWorld() ? "Right-click the floor to add files, links and commands" : "This folder is empty";
        RasterizeText(m_app.scene.TextRequests(crumbs, note), [this, generation, count = crumbs.size()](std::shared_ptr<TextImage> image) {
            if (generation == m_generation && image)
            {
                m_app.scene.SetTextRects(*image, count, m_app.renderer);
                m_app.renderer.SetTextAtlas(std::move(image));
                m_app.frames->Invalidate();
            }
        });
        auto thumbs = m_app.scene.ThumbRequests();
        if (!thumbs.empty())
        {
            LoadThumbnails(std::move(thumbs), [this, generation](std::shared_ptr<ThumbImage> image) {
                if (generation == m_generation && image)
                {
                    m_app.scene.SetThumbTiles(*image, m_app.renderer);
                    m_app.renderer.SetThumbAtlas(std::move(image));
                    m_app.frames->Invalidate();
                }
            });
        }

        if (mode != Mode::Refresh)
        {
            const CameraPose home = Camera::HomePose(m_app.scene.GetLayout());
            CameraPose start = home;
            start.radius *= mode == Mode::Start ? 1.25f : mode == Mode::Enter ? 0.6f : 1.45f;
            m_app.camera.pose = start;
            if (m_app.camera.Walking())
            {
                m_app.camera.PlaceWalker(m_app.scene.GetLayout());
            }
            m_app.camera.FlyTo(home, mode == Mode::Start ? 0.9f : 0.42f, [this]() { m_busy = false; });
        }
        m_app.frames->Animate();
        m_app.frames->Ambient();
        m_app.frames->Invalidate();
    }

    void Navigator::Enter(int index)
    {
        const auto& entries = m_app.scene.Entries();
        if (m_busy || index < 0 || index >= static_cast<int>(entries.size()))
        {
            return;
        }
        const Role role = m_app.formats.RoleOf(entries[index]);
        if (role != Role::Container && role != Role::Gateway)
        {
            return;
        }
        if (role == Role::Gateway && !InWorld())
        {
            Up();
            return;
        }
        m_busy = true;
        m_app.highlights->SetHover(-1);
        // From the world, a folder opens with its real ancestors in the breadcrumb.
        std::vector<Folder> next = m_stack;
        if (InWorld())
        {
            // The world's gateway is named for the way, not the folder.
            next = StackFor(entries[index].uri, role == Role::Gateway ? std::string{} : entries[index].name);
        }
        else
        {
            next.push_back({entries[index].uri, entries[index].name});
        }
        if (m_app.camera.Walking())
        {
            // Walking, you step straight through the door.
            m_stack = std::move(next);
            Show(Mode::Enter);
            return;
        }
        const Vec3 anchor = m_app.scene.Anchor(index);
        CameraPose to = m_app.camera.pose;
        to.target = {anchor.x, 0, anchor.z};
        to.radius = std::max(Camera::MinRadius, m_app.camera.pose.radius * 0.3f);
        m_app.camera.FlyTo(to, 0.32f, [this, next]() {
            m_stack = next;
            Show(Mode::Enter);
        });
        m_app.frames->Animate();
    }

    void Navigator::Up(int levels)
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

    void Navigator::GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri)
    {
        m_busy = true;
        m_app.highlights->SetHover(-1);
        const bool up = mode == Mode::Up;
        CameraPose to = m_app.camera.pose;
        to.radius = up ? std::min(Camera::MaxRadius, m_app.camera.pose.radius * 1.5f) : std::max(Camera::MinRadius, m_app.camera.pose.radius * 0.3f);
        m_app.camera.FlyTo(to, up ? 0.24f : 0.32f, [this, stack = std::move(stack), mode, focusUri]() {
            m_stack = stack;
            Show(mode, focusUri);
        });
        m_app.frames->Animate();
    }

    std::vector<Folder> Navigator::StackFor(const std::string& uri, const std::string& name) const
    {
        std::vector<Folder> stack{m_stack.front()};
        for (Folder& folder : AncestorChain(uri, name, g_get_home_dir()))
        {
            stack.push_back(std::move(folder));
        }
        return stack;
    }

    void Navigator::GoToLocation(const std::string& retry)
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
        AskForLocation(m_app.window->Gtk(), retry.empty() ? "Go to Folder" : "No Such Folder", initial, cwd,
            [this, cwd](std::optional<std::string> typed) {
                if (!typed || m_busy)
                {
                    return;
                }
                g_autoptr(GFile) file = g_file_new_for_commandline_arg_and_cwd(ExpandHome(*typed).c_str(), cwd.c_str());
                g_autofree char* uri = g_file_get_uri(file);
                m_app.stats.Stat({uri}, [this, typed = *typed, target = std::string(uri)](std::vector<Entry> entries) {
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
                    if (m_app.formats.RoleOf(entries.front()) != Role::Container)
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

    bool Navigator::IsDoor(const std::string& uri) const
    {
        const int index = m_app.scene.IndexOf(uri);
        return index >= 0 && m_app.formats.RoleOf(m_app.scene.Entries()[index]) == Role::Gateway;
    }

    void Navigator::Refresh()
    {
        Show(Mode::Refresh);
    }
}
