#pragma once

#include "AppContext.h"
#include "WindowStreams.h"
#include "actions/ActionRegistry.h"

#include <array>
#include <memory>

namespace Gibson
{
    // The live pictures above the app buildings: which windows get a stream,
    // which of the renderer's slots each uses, and keeping the two in step with
    // the landscape. Previews stay on this computer: nothing here reaches sharing.
    class WindowPreviews
    {
    public:
        explicit WindowPreviews(AppContext& app);

        // Follows the buildings, the camera and whether anyone can see them.
        // Cheap; called when any of them may have changed.
        void Sync();
        // A new GL context has none of the pictures.
        void Realized();

        // Whether they can be turned on at all: they need the live landscape.
        bool Available() const { return m_app.config.telemetry; }
        bool Shown() const { return m_app.config.windowPreviews; }
        // Shows or hides them from now on, also after a restart.
        void Toggle();
        // toggle-window-previews.
        void Register(ActionRegistry& actions);

    private:
        struct Slot
        {
            uint64_t id{};
            std::shared_ptr<ThumbImage> image;
        };

        void OnFrame(uint64_t id, std::shared_ptr<ThumbImage> image);
        void OnEnded(uint64_t id);
        void Release(Slot& slot, int index);
        void PlaceQuads();
        void PublishPreviewed();

        AppContext& m_app;
        WindowStreams m_streams;
        std::array<Slot, MaxPreviews> m_slots;
    };
}
