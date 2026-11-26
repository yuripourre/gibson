#pragma once

#include "AppContext.h"
#include "DropTarget.h"
#include "ObjectDrag.h"

#include <string>
#include <vector>

namespace Gibson
{
    // The pointer: hovering (entries and the landscape), clicks and double
    // clicks (an app's building or window pane focuses that window),
    // the breadcrumb, the context menu (from the entry's format view,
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
        // Zooms; with Shift held, pans forward and back instead.
        void OnScroll(double steps, bool shift);
        void OnDragBegin(int button, double x, double y);
        void OnDrag(int button, double x, double y, double dx, double dy);
        void OnDragEnd() { m_drag.End(); }
        // A drag of files (uris; empty when the source has not said) is over (x, y);
        // whether a drop there would be taken.
        bool OnDragOver(double x, double y, const std::vector<std::string>& items);
        void OnDragLeave();
        bool OnDrop(double x, double y, const std::vector<std::string>& items);

    private:
        // What a drop at this ray would do.
        DropDecision DecideAt(const Ray& ray, int index) const;
        void ClearDropFeedback();

        AppContext& m_app;
        ObjectDrag m_drag;
    };
}
