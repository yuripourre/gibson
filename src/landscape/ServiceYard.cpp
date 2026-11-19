#include "ServiceYard.h"

#include "ServiceFigure.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Across, then the next row further in front of the pad.
        constexpr size_t Columns = 16;
        // Room for each robot to read apart from its neighbours.
        constexpr float Step = 0.7f;
        constexpr float FigureHeight = 0.46f;
        // The first row is where this computer's workers used to stand.
        constexpr float FrontGap = 0.75f;
        constexpr float ExtraLabelHeight = 0.16f;

        // Out from the pad's edge, still behind the first row of services.
        constexpr float FenceMargin = 0.3f;
        constexpr float FenceHeight = 0.5f;
        constexpr float FencePostStep = 0.25f;
        constexpr int FenceRails = 3;
        // Thin enough to read as a line, and to throw no shadow.
        constexpr float FenceLine = 0.02f;
        // A little light of its own, below what spills onto the floor (LandGlows).
        constexpr float FenceGlow = 0.18f;
        // Hovering a side: this deep around its line.
        constexpr float FencePickDepth = 0.2f;
        constexpr Vec3 FenceGrayDark = Hex(0x7d8696);
        constexpr Vec3 FenceGrayLight = Hex(0x9aa3b2);

        // Where figure `index` stands: across a row, then the next row toward the camera.
        void ServiceCell(const District& district, size_t index, float& x, float& z)
        {
            const size_t column = index % Columns;
            const size_t row = index / Columns;
            const float span = static_cast<float>(Columns - 1) * Step;
            const Vec3 center = LocalStationCenter(district);
            const float front = StationFrontEdge(center, LocalScale().padDepth) + FrontGap;
            x = center.x - span / 2 + static_cast<float>(column) * Step;
            z = front + static_cast<float>(row) * Step;
        }
    }

    std::string ServiceDetail(const SystemService& service)
    {
        std::string line = service.name + " — " + (service.active.empty() ? std::string("inactive") : service.active);
        if (!service.sub.empty())
        {
            line += " (" + service.sub + ")";
        }
        if (!service.fileState.empty())
        {
            line += ", " + service.fileState;
        }
        if (!service.description.empty())
        {
            line += "\n" + service.description;
        }
        return line;
    }

    void BuildServices(const District& district, const std::vector<SystemService>& services, bool dark, size_t extra, LandGeometry& out)
    {
        for (size_t i = 0; i < services.size(); ++i)
        {
            const SystemService& service = services[i];
            if (service.name.empty())
            {
                continue;
            }
            float x = 0;
            float z = 0;
            ServiceCell(district, i, x, z);
            const bool gray = ServiceGrayedOut(service);
            AddServiceFigure(out, x, 0, z, FigureHeight, ServiceBodyColor(service.name), ServiceLampColor(service.active), gray, ServiceResting(service), dark, service.name, ServiceDetail(service));
        }
        if (extra > 0)
        {
            size_t after = 0;
            for (size_t i = 0; i < services.size(); ++i)
            {
                if (!services[i].name.empty())
                {
                    after = i + 1;
                }
            }
            float x = 0;
            float z = 0;
            ServiceCell(district, after, x, z);
            out.labels.push_back({"+" + std::to_string(extra), x, z, ExtraLabelHeight, PaletteFor(dark).subtext, 1});
        }
    }

    Vec3 FenceColor(const SystemService& service, bool dark)
    {
        if (service.active == "failed")
        {
            return LampRed;
        }
        if (ServiceGrayedOut(service))
        {
            return dark ? FenceGrayDark : FenceGrayLight;
        }
        // Running, or on its way (starting, stopping, reloading).
        return service.active == "active" ? SignalsFor(dark).trace : LampAmber;
    }

    void BuildFence(const District& district, const SystemService& service, bool dark, LandGeometry& out)
    {
        const Vec3 center = LocalStationCenter(district);
        const float depth = LocalScale().padDepth;
        const float minX = center.x - district.padLeft - FenceMargin, maxX = center.x + district.padRight + FenceMargin;
        const float minZ = center.z - depth / 2 - FenceMargin, maxZ = center.z + depth / 2 + FenceMargin;
        const Vec3 color = FenceColor(service, dark);
        const float glow = ServiceGrayedOut(service) && service.active != "failed" ? 0.0f : FenceGlow;
        const auto line = [&](float x, float y, float z, float sx, float sy, float sz) { out.blocks.push_back(Lit(Block(x, y, z, sx, sy, sz, color), glow)); };
        const std::string detail = ServiceDetail(service);
        // Each side from one corner to the next; a side's posts leave its last corner to the next side.
        const std::vector<std::pair<Vec3, Vec3>> sides{{{minX, 0, maxZ}, {maxX, 0, maxZ}}, {{maxX, 0, maxZ}, {maxX, 0, minZ}},
            {{maxX, 0, minZ}, {minX, 0, minZ}}, {{minX, 0, minZ}, {minX, 0, maxZ}}};
        for (const auto& [from, to] : sides)
        {
            const float length = std::fabs(to.x - from.x) + std::fabs(to.z - from.z);
            const int posts = std::max(1, static_cast<int>(std::lround(length / FencePostStep)));
            for (int i = 0; i < posts; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>(posts);
                line(from.x + (to.x - from.x) * t, 0, from.z + (to.z - from.z) * t, FenceLine, FenceHeight, FenceLine);
            }
            const bool alongX = from.z == to.z;
            const float midX = (from.x + to.x) / 2, midZ = (from.z + to.z) / 2;
            for (int rail = 1; rail <= FenceRails; ++rail)
            {
                const float y = FenceHeight * static_cast<float>(rail) / static_cast<float>(FenceRails) - FenceLine;
                line(midX, y, midZ, alongX ? length + FenceLine : FenceLine, FenceLine, alongX ? FenceLine : length + FenceLine);
            }
            const float halfX = alongX ? length / 2 : FencePickDepth / 2, halfZ = alongX ? FencePickDepth / 2 : length / 2;
            out.boxes.push_back({{midX - halfX, 0, midZ - halfZ}, {midX + halfX, FenceHeight, midZ + halfZ}, {service.name, detail, {midX, FenceHeight, midZ}}});
        }
    }
}
