#include "Navigator.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "LiveMarks.h"
#include "Places.h"
#include "ShareUri.h"
#include "Sharing.h"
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
            m_padAnchor.reset();
            ShowWorld(mode, focusUri);
        }
        else
        {
            ShowBrowse(mode, focusUri);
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

    void Navigator::ShowBrowse(Mode mode, const std::string& focusUri)
    {
        const unsigned generation = ++m_generation;
        m_busy = true;
        const std::string uri = m_stack.back().uri;
        if (!m_padAnchor)
        {
            const Layout district = m_app.scene.DistrictLayout();
            m_padAnchor = PadAnchorBehind(district);
        }
        const float padCenterX = m_padAnchor->first;
        const float padBackZ = m_padAnchor->second;
        std::vector<WorldObject> objects = m_app.world.Objects();
        std::vector<std::string> pathUris = PathTargets(objects);
        m_app.stats.Stat(std::move(pathUris),
            [this, generation, mode, focusUri, uri, objects = std::move(objects), padCenterX, padBackZ](std::vector<Entry> stats) {
                if (generation != m_generation || InWorld())
                {
                    return;
                }
                m_app.lister.List(uri, m_app.config.showHidden, m_app.config.maxItems,
                    [this, generation, mode, focusUri, uri, stats = std::move(stats), objects, padCenterX, padBackZ](
                        std::shared_ptr<Listing> listing, const std::string& error) mutable {
                        if (generation != m_generation || InWorld())
                        {
                            return;
                        }
                        if (!listing)
                        {
                            std::cerr << "cannot list " << uri << ": " << error << std::endl;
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
                        const Folder up = UpStack().back();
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
                        auto finish = [this, generation, mode, focusUri, listing = std::move(listing), world = std::move(world), up, padCenterX,
                                          padBackZ, objects](WorldEntries worldReady) mutable {
                            if (generation != m_generation || InWorld())
                            {
                                return;
                            }
                            BrowseScene browse =
                                ComposeBrowseScene(std::move(worldReady), std::move(listing->entries), up, padCenterX, padBackZ, objects, m_app.formats);
                            PresentBrowse(std::move(browse), mode, focusUri, generation);
                        };
                        if (keys.empty())
                        {
                            finish(std::move(world));
                            return;
                        }
                        m_app.models.Load(keys, [finish = std::move(finish), world = std::move(world)](auto meshes) mutable {
                            AttachMeshes(world.entries, meshes);
                            finish(std::move(world));
                        });
                    });
            });
        if (IsShareUri(uri))
        {
            // Another computer's folder: the service says when it changes.
            m_app.watcher.Unwatch();
            return;
        }
        m_app.watcher.Watch(uri, [this](const std::string& changed) {
            if (!m_busy && !InWorld() && changed == m_stack.back().uri)
            {
                Show(Mode::Refresh);
            }
        });
    }

    void Navigator::PresentBrowse(BrowseScene browse, Mode mode, const std::string& focusUri, unsigned generation)
    {
        Scenery scenery;
        scenery.entries = std::move(browse.entries);
        scenery.placed = std::move(browse.layout);
        scenery.crumbs = Crumbs();
        scenery.emptyNote = "This folder is empty";
        scenery.inWorld = true;
        scenery.hasBrowsePad = true;
        scenery.padStart = browse.padStart;
        scenery.pad = browse.pad;
        scenery.worldLayout = std::move(browse.worldLayout);
        scenery.padLayout = std::move(browse.padLayout);
        m_presenter.Present(std::move(scenery), mode, focusUri, [this, generation] { return generation == m_generation; },
            [this] { m_busy = false; });
    }

    void Navigator::ShowWorld(Mode mode, const std::string& focusUri)
    {
        const unsigned generation = ++m_generation;
        m_app.watcher.Unwatch();
        m_busy = true;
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
        Scenery scenery;
        scenery.entries = std::move(world.entries);
        scenery.placed = std::move(layout);
        scenery.crumbs = Crumbs();
        scenery.emptyNote = "Right-click the floor to add files, links and commands";
        scenery.inWorld = true;
        m_presenter.Present(std::move(scenery), mode, focusUri, [this, generation] { return generation == m_generation; },
            [this] { m_busy = false; });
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
        if (role == Role::Gateway && m_app.scene.IsPadEntry(index))
        {
            Up();
            return;
        }
        m_busy = true;
        m_app.highlights->SetHover(-1);
        std::vector<Folder> next = m_stack;
        if (InWorld())
        {
            m_padAnchor = PadAnchorBehind(m_app.scene.DistrictLayout());
            next = StackFor(entries[index].uri, role == Role::Gateway ? std::string{} : entries[index].name);
        }
        else if (m_app.scene.IsPadEntry(index))
        {
            next.push_back({entries[index].uri, entries[index].name});
        }
        else
        {
            next = StackFor(entries[index].uri, role == Role::Gateway ? std::string{} : entries[index].name);
        }
        m_stack = std::move(next);
        Show(Mode::Enter);
    }

    void Navigator::Up(int levels)
    {
        if (m_busy || InWorld())
        {
            return;
        }
        levels = std::clamp(levels, 1, static_cast<int>(m_stack.size()) - 1);
        std::vector<Folder> stack = levels == 1 ? UpStack() : std::vector<Folder>(m_stack.begin(), m_stack.end() - levels);
        const std::string leaving = levels == 1 ? m_stack.back().uri : m_stack[stack.size()].uri;
        m_busy = true;
        m_app.highlights->SetHover(-1);
        m_stack = std::move(stack);
        Show(Mode::Up, leaving);
    }

    void Navigator::GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri)
    {
        m_busy = true;
        m_app.highlights->SetHover(-1);
        if (stack.size() > 1 && m_stack.size() == 1)
        {
            m_padAnchor = PadAnchorBehind(m_app.scene.DistrictLayout());
        }
        m_stack = std::move(stack);
        Show(mode, focusUri);
    }

    std::vector<Folder> Navigator::UpStack() const
    {
        if (m_stack.size() > 1 && IsShareUri(m_stack.back().uri))
        {
            return {m_stack.begin(), m_stack.end() - 1};
        }
        return ParentStack(m_stack, g_get_home_dir());
    }

    std::vector<Folder> Navigator::PeerStackFor(const std::string& uri) const
    {
        std::vector<Folder> stack{m_stack.front()};
        const auto ref = ParseShareUri(uri);
        if (!ref)
        {
            return stack;
        }
        const std::string peer = m_app.sharing ? m_app.sharing->PeerName(ref->fingerprint) : ref->fingerprint;
        stack.push_back({MakeShareUri(ref->fingerprint, {}), peer});
        std::string path;
        for (const std::string& segment : ShareSegments(ref->path))
        {
            path += path.empty() ? segment : "/" + segment;
            stack.push_back({MakeShareUri(ref->fingerprint, path), segment});
        }
        return stack;
    }

    void Navigator::GoToFolder(const std::string& uri)
    {
        if (!m_busy)
        {
            GoTo(StackFor(uri), Mode::Enter, {});
        }
    }

    void Navigator::GoToPeer(const std::string& fingerprint, const std::string& path)
    {
        if (!m_busy)
        {
            GoTo(PeerStackFor(MakeShareUri(fingerprint, path)), Mode::Enter, {});
        }
    }

    void Navigator::LeavePeer()
    {
        if (!m_busy && m_stack.size() > 1)
        {
            GoTo({m_stack.front()}, Mode::Up, m_stack[1].uri);
        }
    }

    std::vector<Folder> Navigator::StackFor(const std::string& uri, const std::string& name) const
    {
        if (IsShareUri(uri))
        {
            return PeerStackFor(uri);
        }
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
