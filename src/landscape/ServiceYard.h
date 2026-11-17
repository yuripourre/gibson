#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Services drawn at once. The rest are a "+N" past the last column.
    inline constexpr size_t MaxShownServices = 256;

    // The cross on the cap. Failed is alert, starting or stopping is hot, running
    // is ok, and anything else is stone. A gray nurse does not use this.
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

    // Disabled, or not running. The whole nurse is gray, cross included, so a
    // disabled unit stays gray even while it is running.
    inline bool ServiceNurseGray(const SystemService& service)
    {
        return service.fileState == "disabled" || service.active.empty() || service.active == "inactive";
    }

    // The words on the hover card: "docker — active (running), enabled".
    std::string ServiceDetail(const SystemService& service);

    // One figure per service, in rows in front of this computer's pad.
    // `extra` is how many did not fit, painted as "+N" after the last one.
    void BuildServices(const District& district, const std::vector<SystemService>& services, bool dark, size_t extra, LandGeometry& out);
}
