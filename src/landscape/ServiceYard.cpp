#include "ServiceYard.h"

#include "ServiceFigure.h"
#include "Station.h"
#include "Theme.h"

namespace Gibson
{
    namespace
    {
        // Across, then the next row further in front of the pad.
        constexpr size_t Columns = 16;
        constexpr float Step = 0.52f;
        constexpr float FigureHeight = 0.46f;
        // The first row is where this computer's workers used to stand.
        constexpr float FrontGap = 0.75f;
        constexpr float ExtraLabelHeight = 0.16f;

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
        const Signals& signals = SignalsFor(dark);
        const TextColors& text = TextColorsFor(dark);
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
            const bool gray = ServiceNurseGray(service);
            const Vec3 cross = ServiceStatusColor(service.active, signals, text);
            AddServiceFigure(out, x, 0, z, FigureHeight, ServiceBodyColor(service.name), cross, gray, dark, service.name, ServiceDetail(service));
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
}
