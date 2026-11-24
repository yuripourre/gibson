#pragma once

#include "LandPart.h"

#include <string>
#include <vector>

namespace Gibson
{
    // A lamp post per network interface, each keeping its place.
    class LinksPart : public LandPart
    {
    public:
        static constexpr size_t MaxLinks = 8;

        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;
        // The interface whose post stands elsewhere (the Wi-Fi card, behind this
        // computer's pad, while Wi-Fi networks are shown); empty for none. False
        // when it already was.
        bool SetDetached(std::string name);

    private:
        std::vector<std::string> m_slots;
        std::string m_detached;
    };
}
