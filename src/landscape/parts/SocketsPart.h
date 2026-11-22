#pragma once

#include "LandPart.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // A plate per listening port, each keeping its place, amber when exposed.
    class SocketsPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        // A port's model that roams (Claude Code's) walks while figures do.
        bool ChangesOverTime(const LandContext& context, float) const override { return m_roams && context.hasArea && context.FiguresMove(); }
        Motion MotionAt(const LandContext& context, float now) const override { return ChangesOverTime(context, now) ? Motion::Smooth : Motion::None; }

    private:
        std::vector<std::string> m_slots;
        std::set<std::string> m_exposed;
        // Who listens, by port.
        std::map<std::string, ListenerOwner> m_owners;
        // Whether a shown port's service has a model that roams.
        bool m_roams{};
    };
}
