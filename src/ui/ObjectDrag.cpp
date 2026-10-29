#include "ObjectDrag.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "WorldEntries.h"

#include <cmath>

namespace Gibson
{
    namespace
    {
        // Pointer travel (logical pixels) before pressing an object becomes moving it.
        constexpr double MoveThreshold = 5;
    }

    bool ObjectDrag::Begin(int button, double x, double y)
    {
        m_index = -1;
        m_moved = false;
        if (button != 1 || m_app.navigator->Busy() || !m_app.navigator->InWorld() || m_app.camera.Walking())
        {
            return false;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        const auto floor = m_app.scene.PickFloor(ray);
        // The gateway out is not an object of the world; it stays put.
        if (index < 0 || !floor || m_app.formats.RoleOf(m_app.scene.Entries()[static_cast<size_t>(index)]) == Role::Gateway)
        {
            return false;
        }
        const Item& item = m_app.scene.GetLayout().items[static_cast<size_t>(index)];
        m_index = index;
        m_offsetX = item.x - floor->x;
        m_offsetZ = item.z - floor->z;
        m_startX = x;
        m_startY = y;
        return true;
    }

    void ObjectDrag::Move(double x, double y)
    {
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
        m_app.scene.MoveEntry(m_index, floor->x + m_offsetX, floor->z + m_offsetZ, m_app.renderer);
        const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(m_index)];
        if (m_app.formats.RoleOf(entry) == Role::Command || !entry.symlinkTarget.empty())
        {
            m_app.marks->UpdateMarks();
        }
        m_app.frames->Invalidate();
    }

    void ObjectDrag::End()
    {
        if (m_index >= 0 && m_moved)
        {
            const Item& item = m_app.scene.GetLayout().items[static_cast<size_t>(m_index)];
            const float x = SnapToGrid(item.x);
            const float z = SnapToGrid(item.z);
            m_app.scene.MoveEntry(m_index, x, z, m_app.renderer);
            m_app.world.Move(m_app.scene.Entries()[static_cast<size_t>(m_index)].id, x, z);
            m_app.camera.SetObstacles(ObstaclesFor(m_app.scene.GetLayout()));
            m_app.marks->UpdateMarks();
            m_app.frames->Invalidate();
            // Cleared once the release has been handled.
            g_idle_add_once([](gpointer data) { static_cast<ObjectDrag*>(data)->m_moved = false; }, this);
        }
        else
        {
            m_moved = false;
        }
        m_index = -1;
    }
}
