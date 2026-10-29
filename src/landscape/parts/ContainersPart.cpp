#include "ContainersPart.h"

#include "AppsPart.h"

namespace Gibson
{
    void ContainersPart::Update(const SystemSnapshot& s, LandContext&)
    {
        std::vector<std::string> names;
        for (const RunningContainer& container : s.containers)
        {
            names.push_back(container.name);
        }
        AssignSlots(m_slots, names, MaxContainers);
        FillPlaces(m_containers, m_slots, s.containers);
    }

    void ContainersPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildContainers(context.district, m_containers, context.dark, out);
    }
}
