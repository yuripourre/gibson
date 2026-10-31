#include "PointerInput.h"

#include "ContextMenu.h"
#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "Layout.h"
#include "Menus.h"
#include "Navigator.h"
#include "ShellBridge.h"
#include "WorldActions.h"
#include "WorldEntries.h"


namespace Gibson
{
    void PointerInput::OnMotion(double x, double y)
    {
        if (m_app.navigator->Busy() || m_drag.Holding())
        {
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->SetHover(index);
        m_app.highlights->SetLandHover(index < 0 && (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad()) ? m_app.landscape.Pick(ray) : std::nullopt);
    }

    void PointerInput::OnLeave()
    {
        m_app.highlights->SetHover(-1);
        m_app.highlights->SetLandHover(std::nullopt);
    }

    void PointerInput::OnClick(double x, double y)
    {
        if (m_app.navigator->Busy() || m_drag.JustMoved())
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
            FocusWindow(pick->windowId);
            return;
        }
        if (!m_app.options.windowed)
        {
            ShowDesktop();
        }
    }

    void PointerInput::OnDoubleClick(double x, double y)
    {
        if (!m_app.navigator->Busy())
        {
            m_app.files->Activate(m_app.scene.PickEntry(m_app.frames->RayAt(x, y)));
        }
    }

    void PointerInput::OnContextMenu(double x, double y)
    {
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
        if (index >= 0)
        {
            const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(index)];
            m_app.menuUri = entry.uri;
            const Place place = m_app.scene.IsPadEntry(index) ? Place::Room : Place::World;
            menu = EntryMenu(m_app.formats, entry, place);
        }
        else
        {
            m_app.menuUri = m_app.navigator->Stack().back().uri;
            bool worldFloor = m_app.navigator->InWorld();
            if (!worldFloor && m_app.scene.HasBrowsePad() && m_app.menuPoint)
            {
                worldFloor = !InsidePad(m_app.scene.BrowsePad(), m_app.menuPoint->x, m_app.menuPoint->z);
            }
            menu = FloorMenu({worldFloor, m_app.camera.Walking(), m_app.navigator->Stack().size() > 1});
        }
        ShowContextMenu(m_app.window->Overlay(), x, y, menu);
    }

    void PointerInput::OnScroll(double steps)
    {
        if (!m_app.navigator->Busy() && !m_app.camera.Walking())
        {
            m_app.highlights->SetHover(-1);
            m_app.camera.Zoom(static_cast<float>(steps));
            m_app.frames->Animate();
        }
    }

    void PointerInput::OnDragBegin(int button, double x, double y)
    {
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

    bool PointerInput::OnDrop(double x, double y, const std::vector<std::string>& items)
    {
        if (m_app.navigator->Busy() || (!m_app.navigator->InWorld() && !m_app.scene.HasBrowsePad()))
        {
            return false;
        }
        const SplitDrops split = SplitModelDrops(items);
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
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
