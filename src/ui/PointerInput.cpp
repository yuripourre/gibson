#include "PointerInput.h"

#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "Menus.h"
#include "Navigator.h"
#include "ContextMenu.h"
#include "WorldActions.h"
#include "WorldEntries.h"

#include <iostream>

namespace Gibson
{
    namespace
    {
        // The GNOME Shell extension's interface (extension/extension.js).
        constexpr const char* ShellBusName = "org.gnome.Shell";
        constexpr const char* ShellPath = "/io/github/yuripourre/Gibson/Shell";
        constexpr const char* ShellInterface = "io.github.yuripourre.Gibson.Shell";
    }

    void ShowDesktop()
    {
        g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (bus == nullptr)
        {
            return;
        }
        g_dbus_connection_call(bus, ShellBusName, ShellPath, ShellInterface, "ShowDesktop", nullptr, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, -1,
            nullptr,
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

    void PointerInput::OnMotion(double x, double y)
    {
        if (m_app.navigator->Busy() || m_drag.Holding())
        {
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->SetHover(index);
        m_app.highlights->SetLandHover(index < 0 && m_app.navigator->InWorld() ? m_app.landscape.Pick(ray) : std::nullopt);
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
        if (index < 0 && !m_app.options.windowed)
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
            menu = EntryMenu(m_app.formats, entry, m_app.navigator->InWorld() ? Place::World : Place::Room);
        }
        else
        {
            m_app.menuUri = m_app.navigator->Stack().back().uri;
            menu = FloorMenu({m_app.navigator->InWorld(), m_app.camera.Walking(), m_app.navigator->Stack().size() > 1});
        }
        ShowContextMenu(m_app.window->Area(), x, y, menu);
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
        if (!m_app.navigator->InWorld() || m_app.navigator->Busy())
        {
            return false;
        }
        std::vector<WorldObject> objects = ObjectsForDrop(items);
        if (objects.empty())
        {
            return false;
        }
        m_app.worldActions->AddObjects(std::move(objects), m_app.scene.PickFloor(m_app.frames->RayAt(x, y)));
        return true;
    }
}
