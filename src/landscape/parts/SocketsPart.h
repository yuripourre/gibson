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

    private:
        std::vector<std::string> m_slots;
        std::set<std::string> m_exposed;
        // Who listens, by port (HolderText).
        std::map<std::string, std::string> m_holders;
    };
}
