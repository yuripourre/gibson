#include "PointerInput.h"

#include "ContextMenu.h"
#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "Layout.h"
#include "Menus.h"
#include "WebTerminals.h"
#include "parts/NeighbourParts.h"
#include "parts/WebPart.h"
#include "Navigator.h"
#include "Obelisk.h"
#include "ShareUri.h"
#include "Sharing.h"
#include "Stocks.h"
#include "parts/WorkersBuilder.h"
#include "WorkerFigure.h"
#include "ShellBridge.h"
#include "ShowPlayer.h"
#include "WindowPreviews.h"
#include "WorldActions.h"
#include "WorldEntries.h"

#include <algorithm>


namespace Gibson
{
    namespace
    {
        // How far one wheel step pans, as a middle drag of this many logical pixels.
        constexpr float ScrollPanPixels = 64;
    }

    void PointerInput::OnMotion(double x, double y)
    {
        if (m_drag.Holding())
        {
            m_drag.UpdateCursor(x, y);
            return;
        }
        if (m_app.navigator->Busy())
        {
            m_drag.ClearCursor();
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->SetHover(index);
        m_app.highlights->SetLandHover(index < 0 && (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad()) ? m_app.landscape.Pick(ray) : std::nullopt);
        m_drag.UpdateCursor(x, y);
    }

    void PointerInput::OnLeave()
    {
        m_app.highlights->SetHover(-1);
        m_app.highlights->SetLandHover(std::nullopt);
        m_drag.ClearCursor();
    }

    void PointerInput::OnClick(double x, double y)
    {
        // A click outside the menu only dismisses it, as a popup's autohide would.
        const bool dismiss = ContextMenuOpen() || ShowPlayerOpen();
        CloseContextMenu();
        CloseShowPlayer();
        if (dismiss || m_app.navigator->Busy() || m_drag.JustMoved())
        {
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int crumb = m_app.scene.PickCrumb(ray);
        const int crumbs = static_cast<int>(m_app.navigator->Stack().size());
        if (crumb >= 0 && crumb < crumbs - 1)
        {
            m_app.navigator->Up(crumbs - 1 - crumb);
            return;
        }
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->Select(index);
        if (index >= 0)
        {
            return;
        }
        // An app's building (or one of its window panes) focuses that window;
        // anything else in the landscape is only there to look at.
        if (const auto pick = (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad()) ? m_app.landscape.Pick(ray) : std::nullopt)
        {
            if (pick->windowId != 0)
            {
                FocusWindow(pick->windowId);
            }
            else if (!pick->appId.empty())
            {
                FocusApp(pick->appId);
            }
            else if (pick->uri == WebBeaconUri)
            {
                m_app.web->ShowQr();
            }
            return;
        }
        if (!m_app.options.windowed)
        {
            ShowDesktop();
        }
    }

    void PointerInput::OnDoubleClick(double x, double y)
    {
        if (m_app.navigator->Busy())
        {
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        if (index < 0 && m_app.sharing && (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad()))
        {
            // A door to another computer.
            if (const auto pick = m_app.landscape.Pick(ray); pick && !pick->uri.empty())
            {
                if (pick->uri == WebBeaconUri)
                {
                    m_app.web->ShowQr();
                }
                else if (IsRunUri(pick->uri))
                {
                    m_app.sharing->RunShared(pick->uri);
                }
                else if (IsShowUri(pick->uri))
                {
                    m_app.sharing->OpenPlayer(pick->uri, x, y);
                }
                else if (const auto worker = ParseWorkerUri(pick->uri))
                {
                    // A worker figure: its computer's door.
                    m_app.sharing->OpenDoor(ShareScheme + worker->fingerprint);
                }
                else
                {
                    m_app.sharing->OpenDoor(pick->uri);
                }
                return;
            }
        }
        m_app.files->Activate(index);
    }

    void PointerInput::OnContextMenu(double x, double y)
    {
        CloseShowPlayer();
        if (m_app.navigator->Busy())
        {
            return;
        }
        m_app.highlights->CancelCard();
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->Select(index);
        m_app.menuPoint = m_app.scene.PickFloor(ray);
        Menu menu;
        const bool landVisible = index < 0 && (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad());
        const auto land = landVisible ? m_app.landscape.Pick(ray) : std::nullopt;
        if (land && land->uri == StockIslandUri)
        {
            m_app.menuUri = land->uri;
            menu = StockMenu(m_app.config.stockSpan, m_app.config.stockPace);
        }
        else if (land && land->uri.starts_with(DeviceUriScheme))
        {
            m_app.menuUri = land->uri;
            menu = DeviceMenu();
        }
        else if (land && land->uri == CpuPrismUri)
        {
            m_app.menuUri = land->uri;
            menu = CpuMenu(!m_app.config.cpuModel.empty());
        }
        else if (land && m_app.sharing && IsShowUri(land->uri))
        {
            m_app.menuUri = land->uri;
            const auto shown = ParseShowUri(land->uri);
            menu = ShowMenu(shown && m_app.sharing->Showing(*shown));
        }
        else if (land && m_app.sharing && IsWorkerUri(land->uri))
        {
            m_app.menuUri = land->uri;
            const auto ref = ParseWorkerUri(land->uri);
            const auto& peers = m_app.sharing->Peers();
            const auto peer = std::find_if(peers.begin(), peers.end(), [&](const PeerView& p) { return ref && p.fingerprint == ref->fingerprint; });
            if (peer == peers.end())
            {
                return;
            }
            // A figure has one job (its menu is that job's) or is a free slot.
            // The pad has one pile. Right-clicking it lists every waiting job, and
            // every running job that can be stopped from here. Another figure still
            // stops the job it is running.
            const std::optional<PadFigure> figure = FindPadFigure(*peer, land->uri);
            if (!figure)
            {
                return;
            }
            std::vector<JobMenu> jobs;
            const std::vector<WorkerQueue> queues = WorkerQueues(*peer);
            if (!queues.empty())
            {
                const WorkerQueue& pile = queues.front();
                const bool onPile = pile.uri == land->uri;
                for (const QueueBrick& brick : pile.jobs)
                {
                    if (brick.id.empty() || (brick.running && peer->self))
                    {
                        continue;
                    }
                    const bool thisFigure = figure->job != nullptr && figure->job->id == brick.id;
                    if (!onPile && !(brick.running && thisFigure))
                    {
                        continue;
                    }
                    JobMenu item;
                    item.label = brick.label.empty() ? brick.id : brick.label;
                    item.uri = MakeJobUri(peer->fingerprint, brick.id);
                    item.running = brick.running;
                    jobs.push_back(std::move(item));
                }
            }
            menu = WorkerMenu({peer->self, Reachable(*peer), figure->job != nullptr, figure->worker == DefaultWorkerName}, jobs);
            if (menu.empty())
            {
                return;
            }
        }
        else if (land && m_app.sharing && !land->uri.empty())
        {
            // A command another computer shares stands on its island: the menu is its door's.
            const auto run = ParseRunUri(land->uri);
            m_app.menuUri = run ? ShareScheme + run->fingerprint : land->uri;
            const auto ref = ParseShareUri(m_app.menuUri);
            const auto& peers = m_app.sharing->Peers();
            const auto peer = std::find_if(peers.begin(), peers.end(), [&](const PeerView& p) { return ref && p.fingerprint == ref->fingerprint; });
            if (peer == peers.end())
            {
                return;
            }
            menu = DoorMenu({peer->self, peer->paired, Reachable(*peer), peer->webPort != 0, !peer->prismModel.empty(), !peer->host.empty(),
                !peer->address.empty() && peer->port != 0, peer->locked});
        }
        else if (index >= 0)
        {
            const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(index)];
            m_app.menuUri = entry.uri;
            const Place place = m_app.scene.IsPadEntry(index) ? Place::Room : Place::World;
            const bool remote = IsShareUri(entry.uri) && m_app.formats.Draggable(entry);
            menu = remote ? RemoteEntryMenu(m_app.formats.IsFolder(entry)) : EntryMenu(m_app.formats, entry, place);
            if (IsRunUri(entry.uri))
            {
                menu = RemoteCommandMenu();
            }
            if (!remote && place == Place::World && m_app.sharing && m_app.formats.Runs(entry))
            {
                std::vector<std::string> computers;
                for (const auto& target : m_app.sharing->RunTargets())
                {
                    computers.push_back(target.name);
                }
                if (!computers.empty())
                {
                    menu.insert(menu.begin() + std::min<size_t>(1, menu.size()), RunOnSection(computers));
                }
            }
        }
        else if (IsShareUri(m_app.navigator->Stack().back().uri))
        {
            m_app.menuUri = m_app.navigator->Stack().back().uri;
            bool files = false;
#ifndef _WIN32
            if (const auto ref = ParseShareUri(m_app.menuUri))
            {
                const PeerView* peer = m_app.sharing ? m_app.sharing->FindPeer(ref->fingerprint) : nullptr;
                files = peer && !peer->self && peer->paired && Reachable(*peer) && !peer->address.empty() && peer->port != 0;
            }
#endif
            menu = RemoteFloorMenu(m_app.navigator->Stack().size() > 1, files);
        }
        else
        {
            m_app.menuUri = m_app.navigator->Stack().back().uri;
            bool worldFloor = m_app.navigator->InWorld();
            if (!worldFloor && m_app.scene.HasBrowsePad() && m_app.menuPoint)
            {
                worldFloor = !InsidePad(m_app.scene.BrowsePad(), m_app.menuPoint->x, m_app.menuPoint->z);
            }
#ifndef _WIN32
            const bool canGoHeadless = !m_app.options.windowed && m_app.sharing && m_app.sharing->Service();
            // The GNOME top bar's Gibson menu has the toggles.
            const bool topBar = true;
#else
            const bool canGoHeadless = false;
            const bool topBar = false;
#endif
            menu = FloorMenu({worldFloor, m_app.camera.Walking(), m_app.navigator->Stack().size() > 1, m_app.previews->Available(), m_app.previews->Shown(),
                m_app.web->Available(), m_app.web->Active(), m_app.config.figuresRoam,
                m_app.sharing && m_app.sharing->Service(), m_app.sharing && m_app.sharing->Service() && m_app.sharing->Service()->RemoteCommands(), m_app.config.lowPower,
                m_app.config.stocks, m_app.sharing && m_app.sharing->Service(), m_app.config.scanDevices, m_app.config.scanWifi, canGoHeadless, topBar});
        }
        ShowContextMenu(m_app.window->Overlay(), x, y, menu);
    }

    void PointerInput::OnScroll(double steps, bool shift)
    {
        if (!m_app.navigator->Busy() && !m_app.camera.Walking())
        {
            m_app.highlights->SetHover(-1);
            if (shift)
            {
                m_app.camera.Pan(0, static_cast<float>(steps) * ScrollPanPixels);
            }
            else
            {
                m_app.camera.Zoom(static_cast<float>(steps));
            }
            m_app.frames->Animate();
        }
    }

    void PointerInput::OnDragBegin(int button, double x, double y)
    {
        CloseContextMenu();
        CloseShowPlayer();
        // A drag that starts on an object moves it; one on the floor orbits.
        m_drag.Begin(button, x, y);
    }

    void PointerInput::OnDrag(int button, double x, double y, double dx, double dy)
    {
        if (m_app.navigator->Busy())
        {
            return;
        }
        if (m_drag.Holding())
        {
            m_drag.Move(x, y);
            return;
        }
        m_app.highlights->SetHover(-1);
        if (button == 1 && m_app.camera.Walking())
        {
            m_app.camera.Look(static_cast<float>(dx), static_cast<float>(dy));
        }
        else if (button == 1)
        {
            m_app.camera.Orbit(static_cast<float>(dx), static_cast<float>(dy));
        }
        else if (!m_app.camera.Walking())
        {
            m_app.camera.Pan(static_cast<float>(dx), static_cast<float>(dy));
        }
        m_app.frames->Animate();
    }

    DropDecision PointerInput::DecideAt(const Ray& ray, int index) const
    {
        const PeerView* door = nullptr;
        bool onScreen = false;
        if (m_app.sharing && index < 0)
        {
            if (const auto pick = m_app.landscape.Pick(ray); pick && !pick->uri.empty())
            {
                std::optional<std::string> fingerprint;
                if (const auto shown = ParseShowUri(pick->uri))
                {
                    fingerprint = shown;
                    onScreen = true;
                }
                else if (const auto ref = ParseShareUri(pick->uri))
                {
                    fingerprint = ref->fingerprint;
                }
                if (fingerprint)
                {
                    const auto& peers = m_app.sharing->Peers();
                    const auto found = std::find_if(peers.begin(), peers.end(), [&](const PeerView& p) { return p.fingerprint == *fingerprint; });
                    door = found == peers.end() ? nullptr : &*found;
                }
            }
        }
        const auto room = ParseShareUri(m_app.navigator->Stack().back().uri);
        return DecideDrop(door, room ? room->fingerprint : std::string(), onScreen);
    }

    void PointerInput::ClearDropFeedback()
    {
        m_app.landscape.SetDrop({}, false, {});
        m_app.landscape.SetShowDrop({}, false, {});
        m_app.landscape.SetPadAccent(false);
        m_app.frames->Ambient();
    }

    bool PointerInput::OnDragOver(double x, double y, const std::vector<std::string>& items)
    {
        if (m_app.navigator->Busy() || (!m_app.navigator->InWorld() && !m_app.scene.HasBrowsePad()))
        {
            ClearDropFeedback();
            return false;
        }
        const int count = static_cast<int>(items.size());
        const Ray ray = m_app.frames->RayAt(x, y);
        const DropDecision decision = DecideAt(ray, m_app.scene.PickEntry(ray));
        const auto& peers = m_app.sharing ? m_app.sharing->Peers() : std::vector<PeerView>{};
        const auto peer = std::find_if(peers.begin(), peers.end(), [&](const PeerView& p) { return p.fingerprint == decision.fingerprint; });
        if (decision.screen)
        {
            const bool media = ShowableDrop(items);
            const bool accepted = decision.kind == DropKind::Show && media;
            m_app.landscape.SetDrop({}, false, {});
            m_app.landscape.SetPadAccent(false);
            if (peer != peers.end())
            {
                m_app.landscape.SetShowDrop(decision.fingerprint, accepted, ShowHint(*peer, accepted, count, media));
            }
            m_app.frames->Ambient();
            return accepted;
        }
        m_app.landscape.SetShowDrop({}, false, {});
        switch (decision.kind)
        {
        case DropKind::Door:
            m_app.landscape.SetDrop(decision.fingerprint, true, DropHint(*peer, true, count));
            m_app.landscape.SetPadAccent(false);
            break;
        case DropKind::Refused:
            m_app.landscape.SetDrop(decision.fingerprint, false, peer == peers.end() ? std::string() : DropHint(*peer, false, count));
            m_app.landscape.SetPadAccent(false);
            break;
        case DropKind::Room:
            m_app.landscape.SetDrop({}, false, {});
            m_app.landscape.SetPadAccent(true);
            break;
        case DropKind::World:
            m_app.landscape.SetDrop({}, false, {});
            m_app.landscape.SetPadAccent(false);
            break;
        case DropKind::Show:
            break;
        }
        m_app.frames->Ambient();
        return decision.kind != DropKind::Refused;
    }

    void PointerInput::OnDragLeave()
    {
        ClearDropFeedback();
    }

    bool PointerInput::OnDrop(double x, double y, const std::vector<std::string>& items)
    {
        ClearDropFeedback();
        if (m_app.navigator->Busy() || (!m_app.navigator->InWorld() && !m_app.scene.HasBrowsePad()))
        {
            return false;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        const DropDecision decision = DecideAt(ray, index);
        if (decision.kind == DropKind::Refused)
        {
            return false;
        }
        if (decision.screen)
        {
            if (decision.kind != DropKind::Show || !ShowableDrop(items))
            {
                return false;
            }
            m_app.sharing->ShowFiles(decision.fingerprint, items);
            return true;
        }
        if (decision.kind == DropKind::Door || decision.kind == DropKind::Room)
        {
            m_app.sharing->SendTo(MakeShareUri(decision.fingerprint, {}), items);
            return true;
        }
        const SplitDrops split = SplitModelDrops(items);
        const auto floor = m_app.scene.PickFloor(ray);
        if (!split.models.empty())
        {
            m_app.worldActions->DropModels(split.models, floor, index);
        }
        if (split.other.empty())
        {
            return !split.models.empty();
        }
        std::vector<WorldObject> objects = ObjectsForDrop(split.other);
        if (objects.empty())
        {
            return !split.models.empty();
        }
        m_app.worldActions->AddObjects(std::move(objects), floor);
        return true;
    }
}
