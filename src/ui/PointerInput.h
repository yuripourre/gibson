#pragma once

#include "AppContext.h"
#include "ObjectDrag.h"

#include <string>
#include <vector>

namespace Gibson
{
    // The pointer: hovering (entries and the landscape), clicks and double
    // clicks, the breadcrumb, the context menu (from the entry's format view,
    // or the floor's), the wheel, drags (moving objects via ObjectDrag, else
    // orbiting, panning or looking around) and drops into the world.
    class PointerInput
    {
    public:
        explicit PointerInput(AppContext& app)
            : m_app{app}
            , m_drag{app}
        {
        }

        void OnMotion(double x, double y);
        void OnLeave();
        void OnClick(double x, double y);
        void OnDoubleClick(double x, double y);
        void OnContextMenu(double x, double y);
        void OnScroll(double steps);
        void OnDragBegin(int button, double x, double y);
        void OnDrag(int button, double x, double y, double dx, double dy);
        void OnDragEnd() { m_drag.End(); }
        bool OnDrop(double x, double y, const std::vector<std::string>& items);

    private:
        AppContext& m_app;
        ObjectDrag m_drag;
    };

    // Clicking the bare floor clears the way, like clicking a wallpaper: the
    // GNOME Shell extension minimizes the workspace's windows (a Wayland
    // client cannot do that itself).
    void ShowDesktop();
}
