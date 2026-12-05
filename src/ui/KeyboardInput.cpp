#include "KeyboardInput.h"

#include "ContextMenu.h"
#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "Keymap.h"
#include "Navigator.h"
#include "Selection.h"
#include "ShowPlayer.h"
#include "Walking.h"
#include "WindowPreviews.h"
#include "WorldActions.h"

#include <memory>

namespace Gibson
{
    namespace
    {
        // A simulated movement key is held this long.
        constexpr guint SimulatedHoldMs = 500;
    }

    bool KeyboardInput::OnKey(guint keyval, GdkModifierType state)
    {
        if (keyval == GDK_KEY_Control_L || keyval == GDK_KEY_Control_R)
        {
            // Held, it sends the services and workers home; the key is still anyone's.
            SetRecall(true);
            return false;
        }
        const std::string selected = m_app.highlights->SelectedUri();
        switch (CommandForKey(keyval, state))
        {
            case KeyCommand::None:
                return false;
            case KeyCommand::Move:
                if (m_held.Press(keyval))
                {
                    UpdateGlide();
                }
                break;
            case KeyCommand::ToggleWalk:
                ToggleWalk(m_app);
                break;
            case KeyCommand::Up:
                m_app.navigator->Up();
                break;
            case KeyCommand::Activate:
                m_app.files->Activate(m_app.scene.Selected());
                break;
            case KeyCommand::Delete:
                RemoveSelected(selected);
                break;
            case KeyCommand::Edit:
                EditSelected(selected);
                break;
            case KeyCommand::Refresh:
                m_app.navigator->Refresh();
                break;
            case KeyCommand::Escape:
                if (ContextMenuOpen())
                {
                    CloseContextMenu();
                    break;
                }
                if (ShowPlayerOpen())
                {
                    CloseShowPlayer();
                    break;
                }
                if (m_app.window && m_app.window->IsFullscreen())
                {
                    m_app.window->LeaveFullscreen();
                    break;
                }
                if (m_app.camera.Walking())
                {
                    ToggleWalk(m_app);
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
            case KeyCommand::ToggleWindowPreviews:
                m_app.previews->Toggle();
                break;
            case KeyCommand::Fullscreen:
                if (m_app.window)
                {
                    m_app.window->EnterFullscreen();
                }
                break;
        }
        return true;
    }

    void KeyboardInput::RemoveSelected(const std::string& uri)
    {
        if (uri.empty())
        {
            return;
        }
        const int index = m_app.scene.IndexOf(uri);
        if (index >= 0 && m_app.scene.IsPadEntry(index))
        {
            m_app.files->TrashEntry(uri);
        }
        else if (index >= 0 && !m_app.scene.Entries()[static_cast<size_t>(index)].id.empty())
        {
            m_app.worldActions->RemoveObject(uri);
        }
        else if (m_app.navigator->InWorld())
        {
            m_app.worldActions->RemoveObject(uri);
        }
        else
        {
            m_app.files->TrashEntry(uri);
        }
    }

    void KeyboardInput::EditSelected(const std::string& uri)
    {
        if (uri.empty())
        {
            return;
        }
        const int index = m_app.scene.IndexOf(uri);
        if (index >= 0 && m_app.scene.IsPadEntry(index))
        {
            m_app.files->RenameEntry(uri);
        }
        else
        {
            m_app.worldActions->EditObject(uri);
        }
    }

    void KeyboardInput::SetRecall(bool recall)
    {
        m_app.landscape.SetRecall(recall);
        m_app.frames->Ambient();
    }

    void KeyboardInput::OnKeyReleased(guint keyval)
    {
        if (keyval == GDK_KEY_Control_L || keyval == GDK_KEY_Control_R)
        {
            SetRecall(false);
        }
        if (m_held.Release(keyval))
        {
            UpdateGlide();
        }
    }

    void KeyboardInput::ReleaseKeys()
    {
        SetRecall(false);
        m_held.Clear();
        UpdateGlide();
    }

    void KeyboardInput::UpdateGlide()
    {
        const HeldKeys::Glide glide = m_held.Wanted();
        m_app.camera.SetGlide(glide.forward, glide.strafe, glide.turn, glide.rise, glide.fast);
        if (glide.Moving())
        {
            m_app.highlights->CancelCard();
        }
        m_app.frames->Animate();
    }

    void KeyboardInput::MoveSelection(int dx, int dz)
    {
        const int next = NextSelection(m_app.scene.GetLayout(), m_app.scene.Selected(), dx, dz);
        if (next >= 0)
        {
            m_app.highlights->Select(next);
        }
    }

    void KeyboardInput::SimulateKey(const std::string& name)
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
                KeyboardInput* self;
                guint keyval;
            };
            g_timeout_add_once(SimulatedHoldMs, [](gpointer data) {
                std::unique_ptr<Hold> hold{static_cast<Hold*>(data)};
                hold->self->OnKeyReleased(hold->keyval);
            }, new Hold{this, keyval});
        }
    }
}
