#pragma once

#include "AppContext.h"
#include "Arrival.h"
#include "Layout.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // What to put on screen: entries (laid out on the grid unless placed),
    // the breadcrumb, and what to say when there is nothing.
    struct Scenery
    {
        std::vector<Entry> entries;
        std::optional<Layout> placed;
        std::vector<std::string> crumbs;
        std::string emptyNote;
        // The world, with the landscape behind it.
        bool inWorld{};
        // While browsing: district and crumbs follow the world and pad separately.
        std::optional<Layout> worldLayout;
        std::optional<Layout> padLayout;
        PadRect pad{};
        size_t padStart{};
        bool hasBrowsePad{};
    };

    // Puts a folder (or the world) on screen: resolves app icons, fills and
    // uploads the scene (new entries grow in on a refresh), lays out the
    // landscape behind the world, rasterizes the labels and loads thumbnails
    // off the main thread, and flies the camera in.
    class Presenter
    {
    public:
        explicit Presenter(AppContext& app)
            : m_app{app}
        {
        }

        // `current` says whether late text and thumbnails still belong (the
        // user may have moved on); `landed` runs when the camera arrives.
        void Present(Scenery scenery, Arrival arrival, const std::string& focusUri, std::function<bool()> current, std::function<void()> landed);

    private:
        AppContext& m_app;
    };
}
