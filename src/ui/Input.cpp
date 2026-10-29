#include "Input.h"

#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "Keymap.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "Popups.h"
#include "Selection.h"
#include "WorldActions.h"
#include "WorldEntries.h"

#include <cmath>
#include <iostream>
#include <memory>

namespace Gibson
{
    namespace
    {
        // A simulated movement key is held this long.
        constexpr guint SimulatedHoldMs = 500;
        // The GNOME Shell extension's interface (extension/extension.js).
        constexpr const char* ShellBusName = "org.gnome.Shell";
        constexpr const char* ShellPath = "/io/github/yuripourre/Gibson/Shell";
        constexpr const char* ShellInterface = "io.github.yuripourre.Gibson.Shell";
        // Pointer travel (logical pixels) before pressing an object becomes moving it.
        constexpr double MoveThreshold = 5;
    }

    Input::Input(AppContext& app)
        : m_app{app}
    {
    }

    void Input::OnMotion(double x, double y)
    {
        if (m_app.navigator->Busy() || m_dragIndex >= 0)
        {
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->SetHover(index);
        m_app.highlights->SetLandHover(index < 0 && m_app.navigator->InWorld() ? m_app.landscape.Pick(ray) : std::nullopt);
    }

    void Input::OnLeave()
    {
        m_app.highlights->SetHover(-1);
        m_app.highlights->SetLandHover(std::nullopt);
    }

    void Input::OnDoubleClick(double x, double y)
    {
        if (!m_app.navigator->Busy())
        {
            m_app.files->Activate(m_app.scene.PickEntry(m_app.frames->RayAt(x, y)));
        }
    }

    void Input::OnScroll(double steps)
    {
        if (!m_app.navigator->Busy() && !m_app.camera.Walking())
        {
            m_app.highlights->SetHover(-1);
            m_app.camera.Zoom(static_cast<float>(steps));
            m_app.frames->Animate();
        }
    }

    void Input::ReleaseKeys()
    {
        m_held.clear();
        UpdateGlide();
    }

    void Input::OnClick(double x, double y)
    {
        if (m_app.navigator->Busy() || m_dragMoved)
        {
            return;
        }
        const Ray ray = m_app.frames->RayAt(x, y);
        const int crumb = m_app.scene.PickCrumb(ray);
        if (crumb >= 0 && crumb < static_cast<int>(m_app.navigator->Stack().size()) - 1)
        {
            m_app.navigator->Up(static_cast<int>(m_app.navigator->Stack().size()) - 1 - crumb);
            return;
        }
        const int index = m_app.scene.PickEntry(ray);
        m_app.highlights->Select(index);
        if (index < 0 && !m_app.options.windowed)
        {
            ShowDesktop();
        }
    }

    // Clicking the bare floor clears the way, like clicking a wallpaper: the
    // GNOME Shell extension minimizes the workspace's windows (a Wayland
    // client cannot do that itself).
    void Input::ShowDesktop()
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

    void Input::OnContextMenu(double x, double y)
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
        MenuContext context{index >= 0, false, m_app.navigator->Stack().size() > 1};
        context.inWorld = m_app.navigator->InWorld();
        context.walking = m_app.camera.Walking();
        if (index >= 0)
        {
            const Entry& entry = m_app.scene.Entries()[index];
            m_app.menuUri = entry.uri;
            context.isFolder = entry.kind == Kind::Folder;
            context.isUrl = entry.kind == Kind::Link;
            context.isCommand = entry.kind == Kind::Command;
            context.isDoor = entry.parentDoor;
        }
        else
        {
            m_app.menuUri = m_app.navigator->Stack().back().uri;
        }
        ShowContextMenu(m_app.window->Area(), x, y, context);
    }

    bool Input::OnKey(guint keyval, GdkModifierType state)
    {
        const std::string selected = m_app.highlights->SelectedUri();
        switch (CommandForKey(keyval, state))
        {
            case KeyCommand::None:
                return false;
            case KeyCommand::Move:
                m_held.insert(gdk_keyval_to_lower(keyval));
                UpdateGlide();
                break;
            case KeyCommand::ToggleWalk:
                ToggleWalk();
                break;
            case KeyCommand::Up:
                m_app.navigator->Up();
                break;
            case KeyCommand::Activate:
                m_app.files->Activate(m_app.scene.Selected());
                break;
            case KeyCommand::Delete:
                if (!selected.empty())
                {
                    if (m_app.navigator->InWorld())
                    {
                        m_app.worldActions->RemoveObject(selected);
                    }
                    else
                    {
                        m_app.files->TrashEntry(selected);
                    }
                }
                break;
            case KeyCommand::Edit:
                if (!selected.empty())
                {
                    if (m_app.navigator->InWorld())
                    {
                        m_app.worldActions->EditObject(selected);
                    }
                    else
                    {
                        m_app.files->RenameEntry(selected);
                    }
                }
                break;
            case KeyCommand::Refresh:
                m_app.navigator->Refresh();
                break;
            case KeyCommand::Escape:
                if (m_app.camera.Walking())
                {
                    ToggleWalk();
                }
                else
                {
                    m_app.highlights->Select(-1);
                }
                break;
            case KeyCommand::SelectLeft:
                MoveSelection(-1, 0);
                break;
            case KeyCommand::SelectRight:
                MoveSelection(1, 0);
                break;
            case KeyCommand::SelectUp:
                MoveSelection(0, -1);
                break;
            case KeyCommand::SelectDown:
                MoveSelection(0, 1);
                break;
            case KeyCommand::NewFolder:
                m_app.files->NewFolder();
                break;
            case KeyCommand::CopyPath:
                m_app.files->CopyPath(selected);
                break;
            case KeyCommand::GoTo:
                m_app.navigator->GoToLocation();
                break;
        }
        return true;
    }

    void Input::OnKeyReleased(guint keyval)
    {
        if (m_held.erase(gdk_keyval_to_lower(keyval)))
        {
            UpdateGlide();
        }
    }

    void Input::UpdateGlide()
    {
        auto held = [this](guint key) { return m_held.count(key) ? 1.0f : 0.0f; };
        const float forward = held(GDK_KEY_w) - held(GDK_KEY_s);
        const float strafe = held(GDK_KEY_d) - held(GDK_KEY_a);
        const float turn = held(GDK_KEY_e) - held(GDK_KEY_q);
        const float rise = held(GDK_KEY_space) - held(GDK_KEY_c);
        const bool fast = m_held.count(GDK_KEY_Shift_L) || m_held.count(GDK_KEY_Shift_R);
        m_app.camera.SetGlide(forward, strafe, turn, rise, fast);
        if (forward != 0 || strafe != 0 || turn != 0 || rise != 0)
        {
            m_app.highlights->CancelCard();
        }
        m_app.frames->Animate();
    }

    void Input::ToggleWalk()
    {
        if (m_app.navigator->Busy())
        {
            return;
        }
        m_app.camera.SetWalking(!m_app.camera.Walking());
        std::cout << (m_app.camera.Walking() ? "walking" : "orbiting") << std::endl;
        m_app.highlights->SetHover(-1);
        m_app.frames->Animate();
    }

    void Input::MoveSelection(int dx, int dz)
    {
        const int next = NextSelection(m_app.scene.GetLayout(), m_app.scene.Selected(), dx, dz);
        if (next >= 0)
        {
            m_app.highlights->Select(next);
        }
    }

    void Input::OnDragBegin(int button, double x, double y)
    {
        m_dragIndex = -1;
        m_dragMoved = false;
        if (button != 1 || m_app.navigator->Busy() || !m_app.navigator->InWorld() || m_app.camera.Walking())
        {
            return;
        }
        // A drag that starts on an object moves it; one on the floor orbits.
        const Ray ray = m_app.frames->RayAt(x, y);
        const int index = m_app.scene.PickEntry(ray);
        const auto floor = m_app.scene.PickFloor(ray);
        // The gateway out is not an object of the world; it stays put.
        if (index >= 0 && floor && !m_app.scene.Entries()[index].parentDoor)
        {
            const Item& item = m_app.scene.GetLayout().items[index];
            m_dragIndex = index;
            m_dragOffsetX = item.x - floor->x;
            m_dragOffsetZ = item.z - floor->z;
            m_dragStartX = x;
            m_dragStartY = y;
        }
    }

    void Input::OnDrag(int button, double x, double y, double dx, double dy)
    {
        if (m_app.navigator->Busy())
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
            if (const auto floor = m_app.scene.PickFloor(m_app.frames->RayAt(x, y)))
            {
                if (!m_dragMoved)
                {
                    m_app.highlights->CancelCard();
                    m_app.highlights->Select(m_dragIndex);
                }
                m_dragMoved = true;
                m_app.scene.MoveEntry(m_dragIndex, floor->x + m_dragOffsetX, floor->z + m_dragOffsetZ, m_app.renderer);
                const Entry& entry = m_app.scene.Entries()[m_dragIndex];
                if (entry.kind == Kind::Command || !entry.symlinkTarget.empty())
                {
                    m_app.marks->UpdateMarks();
                }
                m_app.frames->Invalidate();
            }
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

    void Input::OnDragEnd()
    {
        if (m_dragIndex >= 0 && m_dragMoved)
        {
            const Item& item = m_app.scene.GetLayout().items[m_dragIndex];
            const float x = SnapToGrid(item.x);
            const float z = SnapToGrid(item.z);
            m_app.scene.MoveEntry(m_dragIndex, x, z, m_app.renderer);
            m_app.world.Move(m_app.scene.Entries()[m_dragIndex].id, x, z);
            m_app.camera.SetObstacles(ObstaclesFor(m_app.scene.GetLayout()));
            m_app.marks->UpdateMarks();
            m_app.frames->Invalidate();
            // The release that ends a move must not also count as a click.
            g_idle_add_once([](gpointer data) { static_cast<Input*>(data)->m_dragMoved = false; }, this);
        }
        else
        {
            m_dragMoved = false;
        }
        m_dragIndex = -1;
    }

    bool Input::OnDrop(double x, double y, const std::vector<std::string>& items)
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

    void Input::SimulateKey(const std::string& name)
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
                Input* self;
                guint keyval;
            };
            g_timeout_add_once(SimulatedHoldMs, [](gpointer data) {
                std::unique_ptr<Hold> hold{static_cast<Hold*>(data)};
                hold->self->OnKeyReleased(hold->keyval);
            }, new Hold{this, keyval});
        }
    }
}
