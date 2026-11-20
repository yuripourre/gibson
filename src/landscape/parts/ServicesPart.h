#pragma once

#include "LandPart.h"
#include "ServiceYard.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // A little robot per system service, each keeping its place.
    class ServicesPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        // Running services wander while the window shows.
        bool ChangesOverTime(const LandContext& context, float) const override { return context.hasArea && context.FiguresMove(); }
        Motion MotionAt(const LandContext& context, float) const override { return context.hasArea && context.FiguresMove() ? Motion::Smooth : Motion::None; }

    private:
        std::vector<std::string> m_slots;
        std::vector<SystemService> m_shown;
        size_t m_extra{};
        // The firewall, drawn as a fence rather than a robot; none when it is not here.
        std::optional<SystemService> m_fence;
    };
}
