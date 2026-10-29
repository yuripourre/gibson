#pragma once

#include "ContainerYard.h"
#include "LandPart.h"

namespace Gibson
{
    // A container per running container, each keeping its place.
    class ContainersPart : public LandPart
    {
    public:
        void Update(const SystemSnapshot& snapshot, LandContext& context) override;
        void Build(LandContext& context, LandGeometry& out) const override;

    private:
        std::vector<std::string> m_slots;
        std::vector<LandContainer> m_containers;
    };
}
