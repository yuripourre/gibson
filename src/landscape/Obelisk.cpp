#include "Obelisk.h"

#include "Format.h"
#include "RoamingModel.h"
#include "ServiceModel.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace Gibson
{
    namespace
    {
        // Behind the CPU and around its sides, so nothing stands in front of it.
        constexpr float CoreRing = 1.3f;
        constexpr size_t OneRingCores = 16;
        constexpr float InnerRing = 1.15f;
        constexpr float OuterRing = 1.65f;
        constexpr float ArcOverhang = 0.25f;
        constexpr float CoreBase = 0.35f;
        // At full load about the pyramid's height, a backdrop and not a wall.
        constexpr float CoreRise = 1.3f;
        constexpr float LabelHeight = 0.28f;
        // The temperature tank: this far from the memory tank, red cap at or above this heat.
        constexpr float ThermoGap = 0.08f;
        constexpr float ThermoDanger = 0.9f;
        constexpr float ThermoCap = 0.08f;
        // Along the pad's front: the port plates, then the CPU's label before them.
        constexpr float LabelGap = 1.6f;
        constexpr float SocketRow = 1.05f;
        // The deck over the rim, which alone shows the stall.
        constexpr float SocketStep = 0.5f;
        constexpr float PostHeight = 0.05f;
        constexpr float StatusGlow = 0.35f;
        constexpr float PlateWidth = 0.46f;
        constexpr float PlateHeight = 0.3f;
        constexpr float PlateDepth = 0.06f;
        constexpr float NumberHeight = 0.16f;
        // Clear of the plate when the number leans toward the camera.
        constexpr float NumberGap = 0.12f;
        constexpr float NumberRaise = 0.03f;
        constexpr float ServiceIconSize = 0.4f;
        constexpr float ServiceIconLift = 0.05f;
        constexpr float ServiceIconDimAlpha = 0.45f;
        // A service's model stands this tall on a ledge across the plate's top,
        // no wider than the plate, so neighbours do not touch.
        constexpr float ServiceModelHeight = 0.5f;
        constexpr float LedgeHeight = 0.025f;
        constexpr float LedgeDepth = 0.3f;
        // Installed but not running: greyed.
        constexpr float ServiceModelDim = 0.5f;

        // From the middle of the row outward, so a few ports stay together.
        size_t RowPlace(size_t slot)
        {
            const size_t middle = MaxListening / 2;
            const size_t step = (slot + 1) / 2;
            return slot % 2 == 1 ? middle - step : middle + step;
        }
    }

    float HeatOf(double celsius)
    {
        return std::clamp(static_cast<float>((celsius - 45) / (95 - 45)), 0.0f, 1.0f);
    }

    Vec3 ThermometerPlace(const District& district)
    {
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        const float width = scale.tankWidth / 3;
        return {center.x + scale.memoryX + scale.tankWidth / 2 + ThermoGap + width / 2, scale.padHeight, center.z + scale.tankZ};
    }

    void BuildThermometer(const District& district, const ObeliskState& state, const SystemSnapshot& s, bool dark, LandGeometry& out)
    {
        const Signals& signals = SignalsFor(dark);
        const StationScale scale = LocalScale();
        const Vec3 at = ThermometerPlace(district);
        const float width = scale.tankWidth / 3;
        const bool known = state.celsius > 0;
        const float fill = known ? HeatOf(state.celsius) : 0.0f;
        const Vec3 color = known ? LoadColor(signals, fill) : signals.stone;
        BuildTank(at, width, scale.tankHeight, scale.tankDepth, scale.tankInset / 3, fill, signals.stone, color, out);
        if (known && fill >= ThermoDanger)
        {
            out.blocks.push_back(Lit(Block(at.x, at.y + scale.tankHeight + TankCap, at.z, width, ThermoCap, scale.tankDepth, LoadColor(signals, 1.0f)), 1.0f));
        }
        std::string detail = known ? std::to_string(static_cast<int>(std::lround(s.packageTemp))) + " °C" + (s.throttling ? ", throttling" : "") : "No temperature sensor";
        out.boxes.push_back({{at.x - width / 2, at.y, at.z - scale.tankDepth / 2}, {at.x + width / 2, at.y + scale.tankHeight, at.z + scale.tankDepth / 2},
            {"CPU temperature", detail, {at.x, at.y + scale.tankHeight, at.z}}});
    }

    void BuildObelisk(const District& district, const ObeliskState& state, const SystemSnapshot& s, bool dark, LandGeometry& out,
        const std::shared_ptr<const ModelMesh>& prismModel)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        const float ox = center.x;
        const float oz = center.z;
        // Tasks stalled waiting for CPU redden the rim.
        constexpr float StrainFrom = 0.5f;
        constexpr float StrainSpan = 0.4f;
        const PadRim rim = PadRimFor(signals, true, (state.stall - StrainFrom) / StrainSpan);
        // Only as wide as what stands on it, so it is not centered on the CPU.
        const float padMinX = ox - district.padLeft, padMaxX = ox + district.padRight;
        StationScale pad = scale;
        pad.padWidth = padMaxX - padMinX;
        pad.padHeight = scale.padHeight;
        BuildStationPad((padMinX + padMaxX) / 2, oz, pad, rim, out);

        const float pz = oz + scale.pieceZ;
        const Vec3 glow = state.celsius > 0 ? LoadColor(signals, HeatOf(state.celsius)) : LoadColor(signals, state.cpu);
        const float heat = state.celsius > 0 ? HeatOf(state.celsius) : state.cpu;
        const float apex = BuildPyramid(ox, scale.padHeight, pz, scale.size, glow, out, 0.15f + 0.35f * heat);
        // The model this computer chose stands on the apex; the CPU's boxes reach through it.
        const float top = AddPrismModel(out, prismModel, ox, apex, pz, scale.size, true);

        const std::vector<float>& cores = state.cores;
        const size_t count = cores.size();
        const bool twoRings = count > OneRingCores;
        for (size_t i = 0; i < count; ++i)
        {
            const float radius = twoRings ? (i % 2 == 0 ? OuterRing : InnerRing) : CoreRing;
            // Around the back, from the left side to the right, core 0 first.
            const float span = Pi + 2 * ArcOverhang;
            const float along = count > 1 ? static_cast<float>(i) / static_cast<float>(count - 1) : 0.5f;
            const float angle = Pi - ArcOverhang + span * along;
            const float width = std::min(0.28f, span * radius / static_cast<float>(twoRings ? (count + 1) / 2 : count) * 0.7f);
            const float height = CoreBase + cores[i] * CoreRise;
            const float x = ox + std::cos(angle) * radius;
            const float z = pz + std::sin(angle) * radius;
            out.blocks.push_back(Lit(Block(x, scale.padHeight, z, width, height, width, LoadColor(signals, cores[i])), cores[i] * 0.5f));
            const float busy = i < s.cores.size() ? s.cores[i] : cores[i];
            out.boxes.push_back({{x - width / 2, scale.padHeight, z - width / 2}, {x + width / 2, scale.padHeight + height, z + width / 2},
                {"Core " + std::to_string(i), Percent(busy) + " busy", {x, scale.padHeight + height, z}}});
        }

        float peak = 0;
        for (float core : s.cores)
        {
            peak = std::max(peak, core);
        }
        out.labels.push_back(PadLabel("CPU " + Percent(state.cpu) + (state.celsius > 0 ? "  ·  " + std::to_string(state.celsius) + " °C" : ""), ox,
            oz + LabelGap, LabelHeight, palette.subtext));
        std::string detail = Percent(s.cpu) + " busy over " + std::to_string(s.cores.size()) + " cores, busiest " + Percent(peak) + "\n" +
            "Stalled waiting for CPU " + std::to_string(static_cast<int>(s.cpuPressure)) + "% of the time";
        if (s.packageTemp > 0)
        {
            detail += "\n" + std::to_string(static_cast<int>(std::lround(s.packageTemp))) + " °C" + (s.throttling ? ", throttling" : "");
        }
        const float half = PyramidBaseWidth * scale.size / 2;
        out.boxes.push_back({{ox - half, 0, pz - half}, {ox + half, top, pz + half}, {"CPU", detail, {ox, top, pz}, 0, CpuPrismUri}});
        // Last, to keep the pieces' order; flush with the pad's top, so what stands there meets it.
        BuildPadDeck((padMinX + padMaxX) / 2, oz, pad.padWidth, scale.padDepth, scale, signals, out);
        out.boxes.push_back({{padMinX, 0, oz - scale.padDepth / 2}, {padMaxX, scale.padHeight, oz + scale.padDepth / 2},
            {"CPU", detail, {ox, top, pz}, 0, CpuPrismUri}});
    }

    const ServiceSpec* PortService(const ServiceCatalog* services, int port, const ListenerOwner* listener)
    {
        if (services == nullptr)
        {
            return nullptr;
        }
        return services->ForListener(port, listener != nullptr ? listener->process : std::string_view{}, listener != nullptr ? listener->user : std::string_view{},
            listener != nullptr ? listener->command : std::string_view{});
    }

    std::string HolderText(const ListenerOwner& owner)
    {
        if (!owner.process.empty())
        {
            return "Opened by " + owner.process;
        }
        return owner.user.empty() ? std::string{} : "Opened by a program running as " + owner.user;
    }

    void BuildPortPlate(float px, float pz, float padHeight, int port, uint8_t flags, const ServiceSpec* service, bool dark, const std::string& owner,
        LandGeometry& out, const ListenerOwner* listener, const std::string& uri, const ModelRoam& roam)
    {
        const Signals& signals = SignalsFor(dark);
        const TextColors& text = TextColorsFor(dark);
        const bool listening = (flags & PortListening) != 0;
        const bool open = (flags & PortExposed) != 0;
        const std::string number = std::to_string(port);
        const Vec3 color = !listening ? signals.stone : open ? text.warn : signals.ok;
        const float plateY = padHeight + PostHeight;
        out.blocks.push_back(Lit(Block(px, padHeight, pz, PlateWidth, PostHeight, PlateDepth * 2, color), listening ? StatusGlow : 0.0f));
        out.blocks.push_back(Block(px, plateY, pz, PlateWidth, PlateHeight, PlateDepth, signals.stone));
        out.labels.push_back({number, px, pz + PlateDepth / 2 + NumberGap, NumberHeight, !listening ? text.muted : open ? text.warn : text.ok, 1, true,
            plateY + PlateHeight / 2 + NumberRaise});
        float top = plateY + PlateHeight;
        std::string title = owner.empty() ? "Port " + number : owner + " · Port " + number;
        if (service != nullptr)
        {
            title += " · " + service->label;
        }
        std::string detail = !listening ? "Installed, but not running" : open ? "Listening on the network: other machines can reach it" : "Listening on this machine only";
        if (const std::string holder = listener != nullptr ? HolderText(*listener) : std::string{}; !holder.empty())
        {
            detail += "\n" + holder;
        }
        const std::shared_ptr<const ModelMesh> model = service != nullptr ? ServiceModel(service->model) : nullptr;
        if (model)
        {
            const float scale = std::min(ServiceModelHeight / model->size.y, PlateWidth / std::max({model->size.x, model->size.z, 1e-3f}));
            const float dim = listening ? 1.0f : ServiceModelDim;
            out.blocks.push_back(Block(px, top, pz, PlateWidth, LedgeHeight, LedgeDepth, signals.stone));
            const float stand = top + LedgeHeight;
            // One that roams walks off while its service runs; installed only, it stays.
            const ModelRoam still{};
            const std::string id = "port:" + owner + ":" + number;
            const bool away = AddRoamingModel(out, model, id, {px, stand, pz}, scale, {dim, dim, dim}, listening, service->roams ? roam : still,
                {title, detail, {px, stand + scale * model->size.y, pz}, 0, uri});
            top = away ? stand : stand + scale * model->size.y;
        }
        out.boxes.push_back({{px - PlateWidth / 2, 0, pz - PlateDepth}, {px + PlateWidth / 2, top, pz + PlateDepth}, {title, detail, {px, top, pz}, 0, uri}});
        if (service != nullptr && !model && !service->icon.empty())
        {
            // A black mark on a clear ground: drawn in the text color, so it
            // shows on the dark floor and on the light one.
            out.icons.push_back({ServiceIconId(*service), px, top + ServiceIconSize / 2 + ServiceIconLift, pz, ServiceIconSize, service->icon, {},
                listening ? 1.0f : ServiceIconDimAlpha, PaletteFor(dark).text, true});
        }
        else if (!model && listener != nullptr && !listener->process.empty())
        {
            // In its own colors, as on an app's building.
            out.icons.push_back({listener->process, px, top + ServiceIconSize / 2 + ServiceIconLift, pz, ServiceIconSize, {}, {},
                listening ? 1.0f : ServiceIconDimAlpha});
        }
    }

    Vec3 LocalPlatePlace(const District& district, size_t slot)
    {
        const Vec3 center = LocalStationCenter(district);
        return {center.x + (static_cast<float>(RowPlace(slot)) - static_cast<float>(MaxListening - 1) / 2) * SocketStep, 0, center.z + SocketRow};
    }

    void BuildSockets(const District& district, const std::vector<std::string>& slots, const std::set<std::string>& exposed, bool dark,
        LandGeometry& out, const ServiceCatalog* services, const std::map<std::string, ListenerOwner>& owners, const ModelRoam& roam)
    {
        const StationScale scale = LocalScale();
        const Vec3 center = LocalStationCenter(district);
        for (size_t slot = 0; slot < std::min(slots.size(), MaxListening); ++slot)
        {
            const std::string& port = slots[slot];
            if (port.empty())
            {
                continue;
            }
            const Vec3 place = LocalPlatePlace(district, slot);
            const float px = place.x;
            const float pz = place.z;
            const int number = std::atoi(port.c_str());
            const uint8_t flags = PortListening | (exposed.count(port) > 0 ? PortExposed : 0);
            const auto found = owners.find(port);
            const ListenerOwner* listener = found != owners.end() ? &found->second : nullptr;
            BuildPortPlate(px, pz, scale.padHeight, number, flags, PortService(services, number, listener), dark, {}, out, listener, {}, roam);
        }
    }
}
