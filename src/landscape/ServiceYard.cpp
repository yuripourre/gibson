#include "ServiceYard.h"

#include "ServiceFigure.h"
#include "Theme.h"

namespace Gibson
{
    namespace
    {
        constexpr size_t Rows = 16;
        constexpr float Step = 0.52f;
        constexpr float FigureHeight = 0.46f;
        constexpr float FrontRow = 1.6f;
        // Past the container yard's four columns, so the figures do not stand on the boxes.
        constexpr float Clearance = 5.6f;
        constexpr float ExtraLabelHeight = 0.16f;

        // Where figure `index` stands: column 0 nearest the pad, then outward.
        void ServiceCell(const District& district, size_t index, float& x, float& z)
        {
            const size_t column = index / Rows;
            const size_t row = index % Rows;
            x = district.ox - district.padLeft - Clearance - static_cast<float>(column) * Step;
            z = district.oz + FrontRow - static_cast<float>(row) * Step;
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
            const Vec3 panel = ServiceStatusColor(service.active, signals, text);
            const float glow = ServiceStatusGlow(service.active, service.fileState);
            AddServiceFigure(out, x, 0, z, FigureHeight, ServiceBodyColor(service.name), panel, glow, dark, service.name, ServiceDetail(service));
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
