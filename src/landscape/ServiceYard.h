#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Services drawn at once. The rest are a "+N" past the last column.
    inline constexpr size_t MaxShownServices = 256;

    // How the cap's side panel reads the service. Enabled units shine brighter.
    inline bool ServiceFileEnabled(const std::string& fileState)
    {
        return fileState == "enabled" || fileState == "enabled-runtime";
    }

    inline Vec3 ServiceStatusColor(const std::string& active, const Signals& signals, const TextColors& text)
    {
        if (active == "failed")
        {
            return text.alert;
        }
        if (active == "activating" || active == "deactivating")
        {
            return signals.hot;
        }
        if (active == "active")
        {
            return signals.ok;
        }
        return signals.stone;
    }

    inline float ServiceStatusGlow(const std::string& active, const std::string& fileState)
    {
        constexpr float EnabledGlow = 0.85f;
        constexpr float DimGlow = 0.25f;
        constexpr float EnabledIdleGlow = 0.2f;
        const bool enabled = ServiceFileEnabled(fileState);
        if (active.empty() || active == "inactive")
        {
            return enabled ? EnabledIdleGlow : 0;
        }
        return enabled ? EnabledGlow : DimGlow;
    }

    // The words on the hover card: "docker — active (running), enabled".
    std::string ServiceDetail(const SystemService& service);

    // One figure per service, in a grid to the left of the container yard.
    // `extra` is how many did not fit, painted as "+N" after the last one.
    void BuildServices(const District& district, const std::vector<SystemService>& services, bool dark, size_t extra, LandGeometry& out);
}
