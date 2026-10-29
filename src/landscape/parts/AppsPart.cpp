#include "AppsPart.h"

namespace Gibson
{
    void AppsPart::Update(const SystemSnapshot& s, LandContext& context)
    {
        // Before the places move on: which shown app lost the most memory.
        context.memoryLoss.reset();
        double drop = 0;
        for (size_t i = 0; i < m_apps.size(); ++i)
        {
            if (m_apps[i].name.empty())
            {
                continue;
            }
            double memory = 0;
            for (const RunningApp& app : s.apps)
            {
                memory = app.name == m_apps[i].name ? app.memory : memory;
            }
            if (m_apps[i].exact.memory - memory > drop)
            {
                drop = m_apps[i].exact.memory - memory;
                context.memoryLoss = AppPlace(context.district, i);
            }
        }
        AssignSlots(m_slots, AppsWorthShowing(s.apps, m_slots), MaxApps);
        FillPlaces(m_apps, m_slots, s.apps);
    }

    void AppsPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildApps(context.district, m_apps, m_windows, context.dark, out);
    }
}
