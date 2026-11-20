#pragma once

#include "FigureWalk.h"
#include "LandParts.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Services drawn at once. The rest are a "+N" past the last column.
    inline constexpr size_t MaxShownServices = 256;

    // The lamp on the helmet, in an indicator's usual colors, the same by day
    // and night: green running, amber changing (starting, stopping,
    // reloading), red failed, and off (dark) otherwise. It shows on a gray
    // robot too: a disabled service that runs is still green.
    inline constexpr Vec3 LampGreen = Hex(0x00e05a);
    inline constexpr Vec3 LampAmber = Hex(0xffb000);
    inline constexpr Vec3 LampRed = Hex(0xff1a1a);
    inline constexpr Vec3 LampOff = Hex(0x3a3d42);
    inline Vec3 ServiceLampColor(const std::string& active)
    {
        if (active == "failed")
        {
            return LampRed;
        }
        if (active == "activating" || active == "deactivating" || active == "reloading" || active == "refreshing" || active == "maintenance")
        {
            return LampAmber;
        }
        if (active == "active")
        {
            return LampGreen;
        }
        return LampOff;
    }

    // Disabled, or not running. The whole robot is gray but for its lamp, so a
    // disabled unit stays gray even while it is running.
    inline bool ServiceGrayedOut(const SystemService& service)
    {
        return service.fileState == "disabled" || service.active.empty() || service.active == "inactive";
    }

    // Not running (and not failed): only its helmet, lying on the floor.
    inline bool ServiceResting(const SystemService& service)
    {
        return service.active.empty() || service.active == "inactive";
    }

    // The firewall is no robot in the rows: it is a fence around this
    // computer's pad, a grid of thin lines (BuildFence).
    inline constexpr const char* FenceService = "firewalld";

    // The fence's lines: the pad's rim color (cyan by night) while it runs,
    // red when it failed, amber while it changes, gray when disabled or
    // stopped. Failed stays red even when disabled, as it needs a look.
    Vec3 FenceColor(const SystemService& service, bool dark);

    // Where the fence runs, around the floor: the outline of a pad `width` by
    // `depth` centered at (0, 0), rounded at its corners as its block is
    // (BlockCornerRadius), pushed out by `margin`. A closed loop, counter-
    // clockwise from above, the first point not repeated at the end.
    std::vector<Vec3> FenceOutline(float width, float depth, float margin);

    // The fence around this computer's pad, standing on the floor a little out
    // from its edge and following its rounded outline (FenceOutline): a post
    // every so often and rails along, all thin lines, one mesh tinted by the
    // service's state (FenceColor), lit a little while the firewall runs. Each
    // side answers hover with the service's card.
    void BuildFence(const District& district, const SystemService& service, bool dark, LandGeometry& out);

    // The words on the hover card: "docker — active (running), enabled".
    std::string ServiceDetail(const SystemService& service);

    // One figure per service, in rows in front of this computer's pad.
    // `extra` is how many did not fit, painted as "+N" after the last one.
    // `place` (when given) says where each running one walks now, by its name; it stands at its cell otherwise.
    void BuildServices(const District& district, const std::vector<SystemService>& services, bool dark, size_t extra, LandGeometry& out,
        const FigurePlacer& place = {}, float now = 0);
}
