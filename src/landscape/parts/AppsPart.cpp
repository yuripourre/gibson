#include "AppsPart.h"

#include "Apps.h"

#include <algorithm>
#include <set>

namespace Gibson
{
    void AppsPart::SetWindows(std::vector<OpenWindow> windows, int64_t nowMs)
    {
        m_claude.SeeWindows(windows, nowMs);
        m_windows = std::move(windows);
        UpdateLamps();
    }

    void AppsPart::UpdateLamps()
    {
        for (LandApp& app : m_apps)
        {
            // Only a terminal running Claude: other programs put spinners in titles too.
            const bool claude = !app.exact.claude.empty() || app.exact.foreground == "claude";
            app.claude = claude && app.windowId != 0 ? m_claude.LampOf(app.windowId) : ClaudeLamp{};
        }
    }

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
        std::vector<std::string> held;
        for (const std::string& key : m_slots)
        {
            held.push_back(AppKeyApp(key));
        }
        AssignSlots(m_slots, AppPlaceKeys(AppsWorthShowing(s.apps, held), s.apps, m_windows), MaxApps);
        // A place per window, so FillPlaces' match by name is by app here.
        m_apps.resize(m_slots.size());
        for (size_t i = 0; i < m_slots.size(); ++i)
        {
            if (m_apps[i].key != m_slots[i])
            {
                m_apps[i] = {};
                m_apps[i].key = m_slots[i];
                m_apps[i].name = AppKeyApp(m_slots[i]);
                m_apps[i].windowId = AppKeyWindow(m_slots[i]);
            }
            for (const RunningApp& app : s.apps)
            {
                if (app.name == m_apps[i].name)
                {
                    m_apps[i].exact = app;
                    Snap(m_apps[i].height, MemoryHeight(app.memory), 0.05f);
                    Snap(m_apps[i].load, std::min(1.0f, app.cpu), 0.1f);
                }
            }
        }
        m_claude.SeeSessions(s.apps, context.wallUs / 1000);
        UpdateLamps();
        m_roams = std::any_of(m_apps.begin(), m_apps.end(), [&](const LandApp& app) {
            const ServiceSpec* service = app.name.empty() ? nullptr : CommandService(context.services, app.exact);
            return service != nullptr && service->roams;
        });
        context.district.appColumns = AppColumnsUsed(m_apps);
        context.appWireOrigins.clear();
        std::set<std::string> published;
        for (size_t i = 0; i < m_apps.size(); ++i)
        {
            const LandApp& app = m_apps[i];
            if (app.name.empty() || published.count(app.name))
            {
                continue;
            }
            published.insert(app.name);
            const AppIconChoice icon = AppIconChoiceFor(app.exact);
            context.appWireOrigins[app.name] = {AppPlace(context.district, i), icon.id, icon.file, icon.fallback};
        }
    }

    void AppsPart::Build(LandContext& context, LandGeometry& out) const
    {
        // The area may have been set anew since the last sample.
        context.district.appColumns = AppColumnsUsed(m_apps);
        BuildApps(context.district, m_apps, m_windows, context.dark, out, m_previewed, context.services, {context.Placer(), context.now, {}});
    }
}
