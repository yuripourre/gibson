#include "Navigator.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "LiveMarks.h"
#include "Places.h"
#include "WorldEntries.h"

#include <algorithm>
#include <iostream>
#include <unordered_set>

namespace Gibson
{
    Navigator::Navigator(AppContext& app)
        : m_app{app}
        , m_presenter{app}
        , m_prompt{app}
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
        }
        else
        {
            ShowRoom(mode, focusUri);
        }
    }

    std::vector<std::string> Navigator::Crumbs() const
    {
        std::vector<std::string> crumbs;
        for (const Folder& folder : m_stack)
        {
            crumbs.push_back(folder.name);
        }
        return crumbs;
    }

    void Navigator::ShowRoom(Mode mode, const std::string& focusUri)
    {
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
            const Folder up = ParentStack(m_stack, g_get_home_dir()).back();
            Present({RoomEntries(std::move(listing->entries), up, m_app.formats), std::nullopt, Crumbs(), "This folder is empty", false}, mode,
                focusUri, generation);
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
            WorldEntries world = WorldScene(objects, std::move(stats), m_app.config.root, m_app.formats);
            std::vector<std::string> keys;
            std::unordered_set<std::string> seen;
            for (const WorldObject& object : objects)
            {
                if (!object.model.empty() && seen.insert(object.model).second)
                {
                    keys.push_back(object.model);
                }
            }
            if (keys.empty())
            {
                PresentWorld(std::move(world), mode, focusUri, generation);
                return;
            }
            m_app.models.Load(keys, [this, generation, mode, focusUri, world = std::move(world)](auto meshes) mutable {
                if (generation != m_generation || !InWorld())
                {
                    return;
                }
                AttachMeshes(world.entries, meshes);
                PresentWorld(std::move(world), mode, focusUri, generation);
            });
        });
    }

    void Navigator::PresentWorld(WorldEntries world, Mode mode, const std::string& focusUri, unsigned generation)
    {
        Layout layout = PlacedLayout(world.entries, world.positions, m_app.formats);
        Present({std::move(world.entries), std::move(layout), Crumbs(), "Right-click the floor to add files, links and commands", true}, mode,
            focusUri, generation);
    }

    void Navigator::Present(Scenery scenery, Mode mode, const std::string& focusUri, unsigned generation)
    {
        m_presenter.Present(std::move(scenery), mode, focusUri, [this, generation] { return generation == m_generation; }, [this] { m_busy = false; });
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
        m_prompt.Ask(InWorld() ? std::string{} : m_stack.back().uri, retry, [this](const std::string& folderUri, const std::string& focusUri) {
            if (!m_busy)
            {
                GoTo(StackFor(folderUri), Mode::Enter, focusUri);
            }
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
