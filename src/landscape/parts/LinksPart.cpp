#include "LinksPart.h"

#include "River.h"

namespace Gibson
{
    void LinksPart::Update(const SystemSnapshot& s, LandContext&)
    {
        std::vector<std::string> names;
        for (const NetLink& link : s.links)
        {
            names.push_back(link.name);
        }
        AssignSlots(m_slots, names, MaxLinks);
    }

    void LinksPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildLinks(context.district, m_slots, context.snapshot->links, context.dark, out);
    }
}
