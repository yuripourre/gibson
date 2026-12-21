#include "ObjectDrag.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "Layout.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "ShareUri.h"
#include "Sharing.h"
#include "Window.h"
#include "WorldEntries.h"

#include <glib.h>

#include <cmath>

#include "FigureWalk.h"

namespace Gibson
{
    namespace
    {
        // Pointer travel (logical pixels) before pressing an object becomes moving it.
        constexpr double MoveThreshold = 5;
        // Where on a figure the pointer holds it, below the top of its pick box.
        constexpr float FigureGripBelowTop = 0.2f;
        constexpr const char* GrabCursor = "grab";
        constexpr const char* GrabbingCursor = "grabbing";

        bool DraggableEntryAt(AppContext& app, const Ray& ray)
        {
            const int index = app.scene.PickEntry(ray);
            if (index < 0 || !app.scene.PickFloor(ray) || !app.formats.Draggable(app.scene.Entries()[static_cast<size_t>(index)]))
            {
                return false;
            }
            const Entry& entry = app.scene.Entries()[static_cast<size_t>(index)];
            if (IsRunUri(entry.uri))
            {
                return false;
            }
            const bool worldObject = !entry.id.empty();
            const bool padEntry = app.scene.IsPadEntry(index);
            return (worldObject || padEntry) && LayoutItemFor(app.scene.GetLayout(), index) != nullptr;
        }

        bool DraggableFigureAt(AppContext& app, const Ray& ray)
        {
            const auto pick = app.landscape.Pick(ray);
            return pick && !pick->figure.empty() && app.landscape.CanGrabFigure(pick->figure);
        }

        bool DraggableIslandAt(AppContext& app, const Ray& ray)
        {
            if (app.sharing == nullptr || !app.scene.PickFloor(ray))
            {
                return false;
            }
            const auto pick = app.landscape.Pick(ray);
            if (!pick || pick->uri.empty() || IsRunUri(pick->uri) || IsWorkerUri(pick->uri) || IsJobUri(pick->uri) || IsShowUri(pick->uri))
            {
                return false;
            }
            const auto ref = ParseShareUri(pick->uri);
            return ref && ref->path.empty() && !app.sharing->IsSelf(ref->fingerprint) && app.landscape.IslandOf(ref->fingerprint).has_value();
        }
    }

    void ObjectDrag::UpdateCursor(double x, double y) const
    {
        // Closed hand from the press; open hand only while hovering something movable.
        if (Holding())
        {
            m_app.window->SetCursor(GrabbingCursor);
            return;
        }
        if (m_app.navigator->Busy() || m_app.camera.Walking())
        {
            m_app.window->SetCursor({});
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        m_app.window->SetCursor(DraggableEntryAt(m_app, ray) || DraggableFigureAt(m_app, ray) || DraggableIslandAt(m_app, ray) ? GrabCursor : std::string{});
    }

    void ObjectDrag::ClearCursor() const
    {
        m_app.window->SetCursor({});
    }

    std::string ObjectDrag::RunDoorAt(double x, double y) const
    {
        if (m_app.sharing == nullptr || m_index < 0)
        {
            return {};
        }
        const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(m_index)];
        if (entry.id.empty() || !m_app.formats.Runs(entry))
        {
            return {};
        }
        const auto pick = m_app.landscape.Pick(m_app.frames->RayAt(x, y));
        const auto ref = pick && !pick->uri.empty() ? ParseShareUri(pick->uri) : std::nullopt;
        if (!ref)
        {
            return {};
        }
        for (const auto& target : m_app.sharing->RunTargets())
        {
            if (target.fingerprint == ref->fingerprint)
            {
                return target.fingerprint;
            }
        }
        return {};
    }

    void ObjectDrag::ShowRunDoor(const std::string& fingerprint)
    {
        if (fingerprint == m_runDoor)
        {
            return;
        }
        m_runDoor = fingerprint;
        const std::string hint = fingerprint.empty() ? std::string() : "Run on " + m_app.sharing->PeerName(fingerprint);
        m_app.landscape.SetDrop(fingerprint, !fingerprint.empty(), hint);
        m_app.frames->Ambient();
    }

    bool ObjectDrag::BeginFigure(double x, double y)
    {
        const Ray ray = m_app.frames->RayAt(x, y);
        const auto pick = m_app.landscape.Pick(ray);
        if (!pick || pick->figure.empty() || !m_app.scene.PickFloor(ray) || !m_app.landscape.GrabFigure(pick->figure))
        {
            return false;
        }
        m_figure = pick->figure;
        // The pointer is on the figure's body, a little under its top; once lifted, the body is that much higher.
        m_holdPlane = pick->anchor.y - FigureGripBelowTop + HoldHeight;
        m_startX = m_lastX = x;
        m_startY = m_lastY = y;
        m_app.window->SetCursor(GrabbingCursor);
        return true;
    }

    void ObjectDrag::MoveFigure(double x, double y)
    {
        if (!m_moved && std::hypot(x - m_startX, y - m_startY) < MoveThreshold)
        {
            return;
        }
        // Aim at the plane the lifted body hangs in, not at the floor: the figure then draws under the
        // pointer, and its shadow falls on the floor away from it.
        const Ray ray = m_app.frames->RayAt(x, y);
        if (ray.direction.y > -1e-4f)
        {
            return;
        }
        const float t = (m_holdPlane - ray.origin.y) / ray.direction.y;
        if (t < 0)
        {
            return;
        }
        if (!m_moved)
        {
            m_app.highlights->CancelCard();
        }
        m_moved = true;
        m_lastX = x;
        m_lastY = y;
        m_app.landscape.HoldFigure(ray.origin.x + ray.direction.x * t, ray.origin.z + ray.direction.z * t);
        m_app.frames->Invalidate();
    }

    void ObjectDrag::EndFigure()
    {
        // Let go: it falls to the floor. A press that never moved stays a click.
        m_app.landscape.DropFigure();
        m_app.frames->Invalidate();
        m_figure.clear();
        if (m_moved)
        {
            g_idle_add_once([](gpointer data) {
                auto* self = static_cast<ObjectDrag*>(data);
                self->m_moved = false;
                self->UpdateCursor(self->m_lastX, self->m_lastY);
            }, this);
        }
        else
        {
            UpdateCursor(m_lastX, m_lastY);
        }
    }

    bool ObjectDrag::BeginIsland(double x, double y)
    {
        if (m_app.sharing == nullptr)
        {
            return false;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const auto floor = m_app.scene.PickFloor(ray);
        const auto pick = m_app.landscape.Pick(ray);
        if (!floor || !pick || pick->uri.empty())
        {
            return false;
        }
        // Only the island itself: not a shared command, worker, job or screen.
        if (IsRunUri(pick->uri) || IsWorkerUri(pick->uri) || IsJobUri(pick->uri) || IsShowUri(pick->uri))
        {
            return false;
        }
        const auto ref = ParseShareUri(pick->uri);
        if (!ref || !ref->path.empty() || m_app.sharing->IsSelf(ref->fingerprint))
        {
            return false;
        }
        // A locked island stays where it is: the press falls through to whatever else it does.
        if (const PeerView* locked = m_app.sharing->FindPeer(ref->fingerprint); locked != nullptr && locked->locked)
        {
            return false;
        }
        const auto island = m_app.landscape.IslandOf(ref->fingerprint);
        if (!island || !m_app.landscape.BeginIslandDrag(ref->fingerprint))
        {
            return false;
        }
        m_island = ref->fingerprint;
        m_snapX = island->x;
        m_snapZ = island->z;
        m_offsetX = island->x - floor->x;
        m_offsetZ = island->z - floor->z;
        m_startX = m_lastX = x;
        m_startY = m_lastY = y;
        m_app.window->SetCursor(GrabbingCursor);
        return true;
    }

    void ObjectDrag::MoveIsland(double x, double y)
    {
        if (!m_moved && std::hypot(x - m_startX, y - m_startY) < MoveThreshold)
        {
            return;
        }
        const auto floor = m_app.scene.PickFloor(m_app.frames->RayAt(x, y));
        if (!floor)
        {
            return;
        }
        if (!m_moved)
        {
            m_app.highlights->CancelCard();
        }
        m_moved = true;
        m_lastX = x;
        m_lastY = y;
        m_app.landscape.MoveIslandDrag(floor->x + m_offsetX, floor->z + m_offsetZ);
        m_app.frames->Invalidate();
    }

    void ObjectDrag::EndIsland()
    {
        if (m_moved)
        {
            const auto at = m_app.landscape.IslandOf(m_island);
            const float placedX = SnapToGrid(at ? at->x : m_snapX);
            const float placedZ = SnapToGrid(at ? at->z : m_snapZ);
            m_app.landscape.MoveIslandDrag(placedX, placedZ);
            if (m_app.sharing != nullptr)
            {
                m_app.sharing->MoveIsland(m_island, placedX, placedZ);
            }
            m_app.landscape.EndIslandDrag();
            m_app.frames->Invalidate();
            g_idle_add_once([](gpointer data) {
                auto* self = static_cast<ObjectDrag*>(data);
                self->m_moved = false;
                self->UpdateCursor(self->m_lastX, self->m_lastY);
            }, this);
        }
        else
        {
            m_app.landscape.EndIslandDrag();
            m_moved = false;
        }
        m_island.clear();
        if (!m_moved)
        {
            UpdateCursor(m_lastX, m_lastY);
        }
    }

    bool ObjectDrag::Begin(int button, double x, double y)
    {
        m_index = -1;
        m_moved = false;
        m_padDrag = false;
        m_runDoor.clear();
        m_island.clear();
        m_figure.clear();
        if (button != 1 || m_app.navigator->Busy() || m_app.camera.Walking())
        {
            return false;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        const auto floor = m_app.scene.PickFloor(ray);
        if (index >= 0 && floor && m_app.formats.Draggable(m_app.scene.Entries()[static_cast<size_t>(index)]))
        {
            const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(index)];
            if (!IsRunUri(entry.uri))
            {
                const bool worldObject = !entry.id.empty();
                const bool padEntry = m_app.scene.IsPadEntry(index);
                if (worldObject || padEntry)
                {
                    const Item* item = LayoutItemFor(m_app.scene.GetLayout(), index);
                    if (item != nullptr)
                    {
                        m_index = index;
                        m_padDrag = padEntry && !worldObject;
                        m_snapX = item->x;
                        m_snapZ = item->z;
                        m_offsetX = item->x - floor->x;
                        m_offsetZ = item->z - floor->z;
                        m_startX = m_lastX = x;
                        m_startY = m_lastY = y;
                        m_app.window->SetCursor(GrabbingCursor);
                        return true;
                    }
                }
            }
        }
        return BeginFigure(x, y) || BeginIsland(x, y);
    }

    void ObjectDrag::Move(double x, double y)
    {
        if (!m_figure.empty())
        {
            MoveFigure(x, y);
            return;
        }
        if (!m_island.empty())
        {
            MoveIsland(x, y);
            return;
        }
        // A little jitter while clicking is still a click.
        if (!m_moved && std::hypot(x - m_startX, y - m_startY) < MoveThreshold)
        {
            return;
        }
        const auto floor = m_app.scene.PickFloor(m_app.frames->RayAt(x, y));
        if (!floor)
        {
            return;
        }
        if (!m_moved)
        {
            m_app.highlights->CancelCard();
            m_app.highlights->Select(m_index);
        }
        m_moved = true;
        m_lastX = x;
        m_lastY = y;
        ShowRunDoor(RunDoorAt(x, y));
        m_app.scene.MoveEntry(m_index, floor->x + m_offsetX, floor->z + m_offsetZ, m_app.renderer);
        const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(m_index)];
        if (m_app.formats.Runs(entry) || !entry.symlinkTarget.empty())
        {
            m_app.marks->UpdateMarks();
        }
        m_app.frames->Invalidate();
    }

    void ObjectDrag::End()
    {
        if (!m_figure.empty())
        {
            EndFigure();
            return;
        }
        if (!m_island.empty())
        {
            EndIsland();
            return;
        }
        const auto finishMoved = [this] {
            g_idle_add_once([](gpointer data) {
                auto* self = static_cast<ObjectDrag*>(data);
                self->m_moved = false;
                self->UpdateCursor(self->m_lastX, self->m_lastY);
            }, this);
        };
        if (m_index >= 0 && m_moved && !m_runDoor.empty())
        {
            // Dropped on a door: the command goes there, and stays where it was.
            const std::string fingerprint = m_runDoor;
            const std::string id = m_app.scene.Entries()[static_cast<size_t>(m_index)].id;
            ShowRunDoor({});
            m_app.scene.MoveEntry(m_index, m_snapX, m_snapZ, m_app.renderer);
            m_app.marks->UpdateMarks();
            m_app.frames->Invalidate();
            m_app.sharing->RunOn(fingerprint, id);
            finishMoved();
        }
        else if (m_index >= 0 && m_moved)
        {
            ShowRunDoor({});
            const Item* item = LayoutItemFor(m_app.scene.GetLayout(), m_index);
            if (item != nullptr)
            {
                const float x = SnapToGrid(item->x);
                const float z = SnapToGrid(item->z);
                const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(m_index)];
                if (m_padDrag && m_app.scene.HasBrowsePad())
                {
                    const PadRect& pad = m_app.scene.BrowsePad();
                    if (InsidePad(pad, x, z))
                    {
                        m_app.scene.MoveEntry(m_index, m_snapX, m_snapZ, m_app.renderer);
                    }
                    else
                    {
                        const auto spot = m_app.world.FreeSpotOutside(x, z, pad.minX, pad.maxX, pad.minZ, pad.maxZ);
                        const float px = SnapToGrid(spot.first);
                        const float pz = SnapToGrid(spot.second);
                        if (const WorldObject* existing = m_app.world.FindTarget(entry.uri))
                        {
                            m_app.world.Move(existing->id, px, pz);
                        }
                        else
                        {
                            WorldObject object;
                            object.kind = ObjectKinds::Path;
                            object.target = entry.uri;
                            object.x = px;
                            object.z = pz;
                            m_app.world.Add(std::move(object));
                        }
                        m_app.navigator->Refresh();
                    }
                }
                else if (!entry.id.empty())
                {
                    m_app.scene.MoveEntry(m_index, x, z, m_app.renderer);
                    m_app.world.Move(entry.id, x, z);
                    m_app.camera.SetObstacles(ObstaclesFor(m_app.scene.GetLayout()));
                }
                m_app.marks->UpdateMarks();
                m_app.frames->Invalidate();
            }
            finishMoved();
        }
        else
        {
            m_moved = false;
            UpdateCursor(m_lastX, m_lastY);
        }
        m_index = -1;
        m_padDrag = false;
    }
}
