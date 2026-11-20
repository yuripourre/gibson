#include "ServicesPart.h"

#include <algorithm>

namespace Gibson
{
    void ServicesPart::Update(const SystemSnapshot& snapshot, LandContext&)
    {
        std::vector<std::string> names;
        names.reserve(snapshot.services.size());
        m_fence.reset();
        for (const SystemService& service : snapshot.services)
        {
            if (service.name == FenceService)
            {
                m_fence = service;
                continue;
            }
            names.push_back(service.name);
        }
        AssignSlots(m_slots, names, MaxShownServices);
        m_shown.assign(m_slots.size(), {});
        for (size_t i = 0; i < m_slots.size(); ++i)
        {
            if (m_slots[i].empty())
            {
                continue;
            }
            const auto found = std::find_if(snapshot.services.begin(), snapshot.services.end(), [&](const SystemService& service) { return service.name == m_slots[i]; });
            if (found != snapshot.services.end())
            {
                m_shown[i] = *found;
            }
        }
        size_t placed = 0;
        for (const std::string& name : names)
        {
            if (std::find(m_slots.begin(), m_slots.end(), name) != m_slots.end())
            {
                ++placed;
            }
        }
        m_extra = names.size() - placed;
    }

    void ServicesPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (context.lowPower)
        {
            return;
        }
        BuildServices(context.district, m_shown, context.dark, m_extra, out, context.Placer(), context.now);
        if (m_fence)
        {
            BuildFence(context.district, *m_fence, context.dark, out);
        }
    }
}
