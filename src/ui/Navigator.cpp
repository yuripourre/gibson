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
        , m_stack{g_get_home_dir(), [&app](const std::string& fingerprint) { return app.sharing ? app.sharing->PeerName(fingerprint) : fingerprint; }}
        , m_worldLoader{app}
        , m_browseLoader{app, m_worldLoader}
    {
    }

    void Navigator::Start()
    {
        m_stack.Reset({WorldUri, "World"});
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
        m_app.fs.lister.List(rootUri, m_app.config.showHidden, m_app.config.maxItems, [this](std::shared_ptr<Listing> listing, const std::string& error) {
            if (listing)
            {
                std::vector<Entry> entries = std::move(listing->entries);
                SortEntries(entries, m_app.formats);
                const Layout layout = ComputeLayout(entries, m_app.formats);
                for (const Item& item : layout.items)
                {
                    WorldObject object;
                    object.kind = ObjectKinds::Path;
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

    void Navigator::ShowBrowse(Mode mode, const std::string& focusUri)
    {
        const unsigned generation = ++m_generation;
        m_busy = true;
        const std::string uri = m_stack.Top().uri;
        if (!m_padAnchor)
        {
            m_padAnchor = PadAnchorBehind(m_app.scene.DistrictLayout());
        }
        BrowseRequest request;
        request.uri = uri;
        request.objects = m_app.world.Objects();
        request.up = m_stack.UpStack().back();
        request.padLeftX = m_padAnchor->first;
        request.padBackZ = m_padAnchor->second;
        m_browseLoader.Load(
            std::move(request), [this, generation] { return generation == m_generation && !InWorld(); },
            [this, generation, mode, focusUri, uri](std::optional<BrowseScene> browse, const std::string& error) {
                if (!browse)
                {
                    std::cerr << "cannot list " << uri << ": " << error << std::endl;
                    if (m_stack.Folders().size() > 1)
                    {
                        std::vector<Folder> folders = m_stack.Folders();
                        folders.pop_back();
                        m_stack.Set(std::move(folders));
                        Show(Mode::Up, uri);
                    }
                    else
                    {
                        m_busy = false;
                    }
                    return;
                }
                PresentBrowse(std::move(*browse), mode, focusUri, generation);
            });
        if (IsShareUri(uri))
        {
            // Another computer's folder: the service says when it changes.
            m_app.fs.watcher.Unwatch();
            return;
        }
        m_app.fs.watcher.Watch(uri, [this](const std::string& changed) {
            if (!m_busy && !InWorld() && changed == m_stack.Top().uri)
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
        scenery.crumbs = m_stack.Crumbs();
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
        m_app.fs.watcher.Unwatch();
        m_busy = true;
        m_worldLoader.Load(
            m_app.world.Objects(), [this, generation] { return generation == m_generation && InWorld(); },
            [this, generation, mode, focusUri](WorldEntries world) { PresentWorld(std::move(world), mode, focusUri, generation); });
    }

    void Navigator::PresentWorld(WorldEntries world, Mode mode, const std::string& focusUri, unsigned generation)
    {
        // A weak computer shows only the live landscape: no files, folders or links, and no heading. They go
        // before the layout is made, so every index in it still names an entry.
        const bool bare = m_app.config.lowPower;
        if (bare)
        {
            world.entries.clear();
            world.positions.clear();
        }
        Layout layout = PlacedLayout(world.entries, world.positions, m_app.formats);
        Scenery scenery;
        scenery.entries = std::move(world.entries);
        scenery.placed = std::move(layout);
        scenery.crumbs = bare ? std::vector<std::string>{} : m_stack.Crumbs();
        scenery.emptyNote = bare ? std::string() : "Right-click the floor to add files, links and commands";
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
        const FormatTraits& traits = m_app.formats.TraitsOf(entries[index]);
        const bool gateway = !traits.Draggable();
        if (!traits.OpensAsRoom())
        {
            return;
        }
        if (gateway && m_app.scene.IsPadEntry(index))
        {
            Up();
            return;
        }
        m_busy = true;
        m_app.highlights->SetHover(-1);
        std::vector<Folder> next = m_stack.Folders();
        if (InWorld())
        {
            m_padAnchor = PadAnchorBehind(m_app.scene.DistrictLayout());
            next = m_stack.StackFor(entries[index].uri);
        }
        else if (m_app.scene.IsPadEntry(index))
        {
            next.push_back({entries[index].uri, entries[index].name});
        }
        else
        {
            next = m_stack.StackFor(entries[index].uri);
        }
        m_stack.Set(std::move(next));
        Show(Mode::Enter);
    }

    void Navigator::Up(int levels)
    {
        if (m_busy || InWorld())
        {
            return;
        }
        NavigationStack::Ascent ascent = m_stack.Ascend(levels);
        m_busy = true;
        m_app.highlights->SetHover(-1);
        m_stack.Set(std::move(ascent.stack));
        Show(Mode::Up, ascent.leaving);
    }

    void Navigator::GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri)
    {
        m_busy = true;
        m_app.highlights->SetHover(-1);
        if (stack.size() > 1 && m_stack.InWorld())
        {
            m_padAnchor = PadAnchorBehind(m_app.scene.DistrictLayout());
        }
        m_stack.Set(std::move(stack));
        Show(mode, focusUri);
    }

    void Navigator::GoToFolder(const std::string& uri)
    {
        if (!m_busy)
        {
            GoTo(m_stack.StackFor(uri), Mode::Enter, {});
        }
    }

    void Navigator::GoToPeer(const std::string& fingerprint, const std::string& path)
    {
        if (!m_busy)
        {
            GoTo(m_stack.PeerStackFor(MakeShareUri(fingerprint, path)), Mode::Enter, {});
        }
    }

    void Navigator::LeavePeer()
    {
        if (!m_busy && !InWorld())
        {
            GoTo({m_stack.World()}, Mode::Up, m_stack.Folders()[1].uri);
        }
    }

    void Navigator::GoToLocation(const std::string& retry)
    {
        m_prompt.Ask(InWorld() ? std::string{} : m_stack.Top().uri, retry, [this](const std::string& folderUri, const std::string& focusUri) {
            if (!m_busy)
            {
                GoTo(m_stack.StackFor(folderUri), Mode::Enter, focusUri);
            }
        });
    }

    bool Navigator::IsDoor(const std::string& uri) const
    {
        const int index = m_app.scene.IndexOf(uri);
        return index >= 0 && !m_app.formats.Draggable(m_app.scene.Entries()[index]);
    }

    void Navigator::Refresh()
    {
        Show(Mode::Refresh);
    }

    void Navigator::Register(ActionRegistry& actions)
    {
        actions.Add("up", [this](const std::string&) { Up(); });
        actions.Add("refresh", [this](const std::string&) { Refresh(); });
        actions.Add("go-to", [this](const std::string&) { GoToLocation(); });
    }
}
