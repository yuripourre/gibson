#pragma once

#include "Apps.h"
#include "LandPart.h"

#include <set>

namespace Gibson
{
    // A building per running app, or per window for an app with some, each keeping its place; hands on where the
    // app that lost the most memory since the last sample stands.
    class AppsPart : public LandPart
    {
    public:
        // The desktop's open windows, shown as a building each.
        // `nowMs` is the wall clock in milliseconds, for pairing Claude sessions.
        void SetWindows(std::vector<OpenWindow> windows, int64_t nowMs);
        // The windows whose live picture is showing, so clicks on it reach them.
        void SetPreviewed(std::set<uint64_t> previewed) { m_previewed = std::move(previewed); }
        const std::set<uint64_t>& Previewed() const { return m_previewed; }

        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        // A terminal's model that roams (Claude Code's) walks while figures do.
        bool ChangesOverTime(const LandContext& context, float) const override { return m_roams && context.hasArea && context.FiguresMove(); }
        Motion MotionAt(const LandContext& context, float now) const override { return ChangesOverTime(context, now) ? Motion::Smooth : Motion::None; }

    private:
        // Each place's Claude lamp, from the pairing.
        void UpdateLamps();

        ClaudePairing m_claude;
        std::vector<std::string> m_slots;
        std::vector<LandApp> m_apps;
        std::vector<OpenWindow> m_windows;
        std::set<uint64_t> m_previewed;
        // Whether a shown terminal runs a service whose model roams.
        bool m_roams{};
    };

    // Apps or containers into their places: quantized for drawing, exact for
    // the hover card; a place whose name changed starts over.
    template <typename Shown, typename Running>
    void FillPlaces(std::vector<Shown>& shown, const std::vector<std::string>& slots, const std::vector<Running>& running)
    {
        shown.resize(slots.size());
        for (size_t i = 0; i < slots.size(); ++i)
        {
            if (shown[i].name != slots[i])
            {
                shown[i] = {};
                shown[i].name = slots[i];
            }
            for (const Running& item : running)
            {
                if (item.name == shown[i].name)
                {
                    shown[i].exact = item;
                    Snap(shown[i].height, MemoryHeight(item.memory), 0.05f);
                    Snap(shown[i].load, std::min(1.0f, item.cpu), 0.1f);
                }
            }
        }
    }
}
