#pragma once

#include "AppContext.h"
#include "HeldKeys.h"

#include <gtk/gtk.h>

#include <string>

namespace Gibson
{
    // Keys: commands (Keymap) on press, and movement keys held to glide.
    class KeyboardInput
    {
    public:
        explicit KeyboardInput(AppContext& app)
            : m_app{app}
        {
        }

        // Whether the key meant something.
        bool OnKey(guint keyval, GdkModifierType state);
        void OnKeyReleased(guint keyval);
        // Forgets held keys (focus lost, or paused).
        void ReleaseKeys();
        // Presses `name` ("ctrl+shift+n" style), holding movement keys a moment.
        void SimulateKey(const std::string& name);

    private:
        void UpdateGlide();
        // Ctrl is held: the services and workers run home.
        void SetRecall(bool recall);
        void MoveSelection(int dx, int dz);
        // Delete and F2: in the world they act on the object, in a room on the file.
        void RemoveSelected(const std::string& uri);
        void EditSelected(const std::string& uri);

        AppContext& m_app;
        HeldKeys m_held;
    };
}
