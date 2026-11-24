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

    bool LinksPart::SetDetached(std::string name)
    {
        if (name == m_detached)
        {
            return false;
        }
        m_detached = std::move(name);
        return true;
    }

    void LinksPart::Build(LandContext& context, LandGeometry& out) const
    {
        // A detached post keeps its slot empty, so the others stay where they are.
        std::vector<std::string> slots = m_slots;
        for (std::string& slot : slots)
        {
            if (!m_detached.empty() && slot == m_detached)
            {
                slot.clear();
            }
        }
        BuildLinks(context.district, slots, context.snapshot->links, context.dark, out);
    }
}
