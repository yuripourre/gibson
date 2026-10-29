#pragma once

#include "AppContext.h"

#include <gtk/gtk.h>

#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // Pointer and keyboard: picking, clicks, the context menu, keys and held
    // movement keys, moving objects by dragging, orbiting, and drops.
    class Input
    {
    public:
        explicit Input(AppContext& app);

        void OnMotion(double x, double y);
        void OnLeave();
        void OnClick(double x, double y);
        void OnDoubleClick(double x, double y);
        void OnContextMenu(double x, double y);
        void OnScroll(double steps);
        bool OnKey(guint keyval, GdkModifierType state);
        void OnKeyReleased(guint keyval);
        // Forgets held keys (focus lost, or paused).
        void ReleaseKeys();
        void OnDragBegin(int button, double x, double y);
        void OnDrag(int button, double x, double y, double dx, double dy);
        void OnDragEnd();
        bool OnDrop(double x, double y, const std::vector<std::string>& items);
        void ToggleWalk();
        // Presses `name` ("ctrl+shift+n" style), holding movement keys a moment.
        void SimulateKey(const std::string& name);

    private:
        void ShowDesktop();
        void UpdateGlide();
        void MoveSelection(int dx, int dz);

        AppContext& m_app;
        std::set<guint> m_held;
        int m_dragIndex{-1};
        bool m_dragMoved{};
        float m_dragOffsetX{}, m_dragOffsetZ{};
        double m_dragStartX{}, m_dragStartY{};
    };
}
