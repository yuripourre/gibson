#include "NeighbourParts.h"

#include "DeviceIcons.h"
#include "DeviceInventory.h"
#include "Format.h"
#include "River.h"
#include "ServiceModel.h"
#include "Station.h"
#include "Theme.h"

#include <glib.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Gibson
{
    namespace
    {
        // Devices: from one step left of the first lamp post, leftward.
        constexpr float DeviceStep = 1.1f;
        constexpr float DeviceSize = 0.3f;
        constexpr float RouterWidth = 0.42f;
        constexpr float RouterHeight = 0.24f;
        constexpr float AntennaHeight = 0.32f;
        constexpr float AntennaWidth = 0.03f;
        constexpr float DeviceLabelGap = 0.42f;
        constexpr float DeviceLabelHeight = 0.14f;
        // Masts: at the water's edge, in front of the river and behind the devices.
        constexpr float MastWaterGap = 0.05f;
        constexpr float MastStep = 1.2f;
        constexpr float MastWidth = 0.06f;
        // Channel ladder on the pole: same span for every band, one step per channel.
        constexpr float MastBead = 0.08f;
        constexpr float MastBeadFloor = 0.04f;
        constexpr float MastBeadGlow = 0.6f;
        constexpr float ChannelSpan = 1.0f;
        // Shortest pole holds the full ladder; signal lengthens it above that.
        constexpr float ChannelPoleMin = MastBeadFloor + ChannelSpan + MastBead;
        constexpr float MastSignalReach = 0.8f;
        constexpr float MastLamp = 0.16f;
        constexpr float MastLabelLift = 0.2f;
        constexpr float MastLabelHeight = 0.15f;
        constexpr float PickHalf = 0.3f;
        // Antenna bars on the lamp: one tall for 2.4 GHz, two for 5, three short for 6.
        constexpr float MastAntennaWidth = 0.03f;
        constexpr float MastAntenna24 = 0.42f;
        constexpr float MastAntenna5 = 0.28f;
        constexpr float MastAntenna6 = 0.18f;
        constexpr float MastAntennaGap = 0.06f;
        constexpr int Channel24Min = 1;
        constexpr int Channel24Max = 14;
        constexpr int Channel5Min = 30;
        constexpr int Channel5Max = 184;
        constexpr int Channel6Min = 1;
        constexpr int Channel6Max = 233;

        // How many bars, and how tall: 0 when the frequency is unknown.
        int MastAntennaCount(int frequency)
        {
            const std::string band = WifiBand(frequency);
            if (band == "2.4 GHz")
            {
                return 1;
            }
            if (band == "5 GHz")
            {
                return 2;
            }
            if (band == "6 GHz")
            {
                return 3;
            }
            return 0;
        }

        float MastAntennaHeight(int frequency)
        {
            const int count = MastAntennaCount(frequency);
            return count == 1 ? MastAntenna24 : count == 2 ? MastAntenna5 : count == 3 ? MastAntenna6 : 0;
        }

        // Band channel limits; empty when the frequency is unknown.
        bool ChannelBand(int frequency, int& low, int& high)
        {
            const std::string band = WifiBand(frequency);
            if (band == "2.4 GHz")
            {
                low = Channel24Min;
                high = Channel24Max;
                return true;
            }
            if (band == "5 GHz")
            {
                low = Channel5Min;
                high = Channel5Max;
                return true;
            }
            if (band == "6 GHz")
            {
                low = Channel6Min;
                high = Channel6Max;
                return true;
            }
            return false;
        }

        // Absolute height of the bead's bottom for this channel; negative when unknown.
        float ChannelBeadY(int frequency, int channel)
        {
            if (channel <= 0)
            {
                return -1;
            }
            int low = 0;
            int high = 0;
            if (!ChannelBand(frequency, low, high) || high <= low)
            {
                return -1;
            }
            const float step = ChannelSpan / static_cast<float>(high - low);
            return MastBeadFloor + static_cast<float>(std::clamp(channel, low, high) - low) * step;
        }

        // Blue on 2.4 GHz, gold on 5 and 6.
        Vec3 ChannelBeadColor(int frequency, bool dark)
        {
            if (WifiBand(frequency) == "2.4 GHz")
            {
                return Hex(dark ? 0x4aa8ff : 0x2a6fd4);
            }
            return MarkerColor(dark);
        }

        void PlaceMastAntenna(Vec3 at, float lampTop, int frequency, Vec3 stone, LandGeometry& out)
        {
            const int count = MastAntennaCount(frequency);
            if (count == 0)
            {
                return;
            }
            const float height = MastAntennaHeight(frequency);
            for (int i = 0; i < count; ++i)
            {
                const float dx = count == 1 ? 0 : (static_cast<float>(i) - static_cast<float>(count - 1) / 2.0f) * MastAntennaGap;
                out.blocks.push_back(Block(at.x + dx, lampTop, at.z, MastAntennaWidth, height, MastAntennaWidth, stone));
            }
        }

        void PlaceChannelBead(Vec3 at, int frequency, bool dark, LandGeometry& out)
        {
            const float y = ChannelBeadY(frequency, WifiChannel(frequency));
            if (y < 0)
            {
                return;
            }
            out.blocks.push_back(Lit(Block(at.x, y, at.z, MastBead, MastBead, MastBead, ChannelBeadColor(frequency, dark)), MastBeadGlow));
        }
        // A device's model (data/devices/*.ini), clear of the next one: wide for a
        // screen, tall for a phone. The fitted mesh keeps its own proportions.
        constexpr float IconFootprint = 0.5f;
        constexpr float IconHeight = 0.7f;
        // Quiet, as an unlit model is: its own colors, half as bright.
        constexpr float StaleIconTint = 0.5f;
        constexpr float IconShadowSpread = 0.4f;
        constexpr float IconShadowOpacity = 0.35f;
        constexpr float IconShadowBlur = 0.2f;
        // The bus: its trunk between the masts and the devices, and where the
        // pad's trace turns, in front of the devices' names.
        constexpr float BusWaterGap = 0.45f;
        constexpr float BusApproachGap = 1.75f;
        constexpr float BusWidth = 0.04f;
        constexpr float BusAlpha = 0.5f;
        // The card's post, as the bank's lamp posts are, a little behind the pad.
        constexpr float CardGap = 0.55f;
        constexpr float CardPostHeight = 0.55f;
        constexpr float CardPostWidth = 0.08f;
        constexpr float CardLamp = 0.2f;

        std::string Ago(double seconds)
        {
            return seconds < 60 ? std::string("just now") : FormatDuration(seconds) + " ago";
        }

        bool Unprotected(const WifiNetwork& network)
        {
            return network.security == "Open" || network.security == "WEP";
        }

        const std::vector<DeviceIconRule>& IconRules()
        {
            static const std::vector<DeviceIconRule> rules = LoadDeviceIcons(InventoryFolders());
            return rules;
        }

        // The model from data/devices, where the block would be. 0 when no rule
        // matches, or the model cannot be read.
        float PlaceIcon(const NetworkDevice& device, Vec3 at, bool recent, bool warned, const Signals& signals, LandGeometry& out)
        {
            const DeviceIconRule* rule = IconForDevice(IconRules(), device);
            if (rule == nullptr)
            {
                return 0;
            }
            const std::shared_ptr<const ModelMesh> model = ServiceModel(rule->model);
            if (!model)
            {
                return 0;
            }
            const float scale = std::min(IconHeight / model->size.y, IconFootprint / std::max({model->size.x, model->size.z, 1e-3f}));
            // A red flag replaces the fabric with the alarm color; otherwise the model's own colors.
            const Vec3 tint = warned ? signals.alert : recent ? Vec3{1, 1, 1} : Vec3{StaleIconTint, StaleIconTint, StaleIconTint};
            AddModelInstance(out, model, {{at.x, 0, at.z}, scale, {tint.x, tint.y, tint.z}, 0, rule->yaw});
            const float half = scale * std::max(model->size.x, model->size.z) * IconShadowSpread;
            out.shadows.push_back({{at.x, at.z}, {half, half}, half, IconShadowOpacity, IconShadowBlur, 0});
            return std::max(scale * model->size.y, DeviceSize);
        }
    }

    Vec3 NetworkDevicePlace(const District& district, size_t slot)
    {
        return {LinkPostX(district, 0) - LinkPostStep - static_cast<float>(slot) * DeviceStep, 0, LinkPostZ(district)};
    }

    Vec3 WifiMastPlace(const District& district, size_t index, size_t count)
    {
        const float offset = (static_cast<float>(index) - static_cast<float>(count == 0 ? 0 : count - 1) / 2.0f) * MastStep;
        return {district.ox + offset, 0, RiverNearEdge(district) + MastWaterGap};
    }

    bool BeforeInMastOrder(const WifiNetwork& a, const WifiNetwork& b)
    {
        const bool aHidden = a.ssid == "(hidden)";
        const bool bHidden = b.ssid == "(hidden)";
        if (aHidden != bHidden)
        {
            return bHidden;
        }
        g_autofree char* aFolded = g_utf8_casefold(a.ssid.c_str(), -1);
        g_autofree char* bFolded = g_utf8_casefold(b.ssid.c_str(), -1);
        g_autofree char* aKey = g_utf8_collate_key(aFolded, -1);
        g_autofree char* bKey = g_utf8_collate_key(bFolded, -1);
        const int order = std::strcmp(aKey, bKey);
        return order != 0 ? order < 0 : a.strength > b.strength;
    }

    const WifiNetwork* NeighboursPart::Home() const
    {
        const auto home = std::find_if(m_scan.networks.begin(), m_scan.networks.end(), [](const WifiNetwork& n) { return n.connected; });
        return home == m_scan.networks.end() ? nullptr : &*home;
    }

    float NeighbourBusZ(const District& district)
    {
        return RiverNearEdge(district) + BusWaterGap;
    }

    Vec3 WifiCardPlace(const District& district)
    {
        const Vec3 station = LocalStationCenter(district);
        return {station.x, 0, station.z - LocalScale().padDepth / 2 - CardGap};
    }

    std::string DeviceTitle(const NetworkDevice& device)
    {
        if (!device.name.empty())
        {
            return device.name;
        }
        if (!device.vendor.empty() && device.vendor != "private address")
        {
            return device.vendor;
        }
        return device.router ? std::string("Router") : device.address;
    }

    std::string WifiDetail(const WifiNetwork& network)
    {
        std::string detail = "Signal " + std::to_string(network.strength) + "%";
        if (const std::string band = WifiBand(network.frequency); !band.empty())
        {
            detail += " · " + band;
            if (const int channel = WifiChannel(network.frequency); channel > 0)
            {
                detail += ", channel " + std::to_string(channel);
            }
        }
        detail += " · " + network.security;
        if (network.accessPoints > 1)
        {
            detail += "\n" + std::to_string(network.accessPoints) + " access points";
        }
        if (network.connected)
        {
            detail += "\nThis computer is on it" + (network.iface.empty() ? std::string() : " (" + network.iface + ")");
        }
        else if (Unprotected(network))
        {
            detail += "\nNot protected: what goes over it can be read";
        }
        return detail;
    }

    bool NeighboursPart::SetDevices(std::vector<NetworkDevice> devices)
    {
        if (devices == m_devices)
        {
            return false;
        }
        m_devices = std::move(devices);
        std::vector<std::string> addresses;
        for (const NetworkDevice& device : m_devices)
        {
            addresses.push_back(device.address);
        }
        AssignSlots(m_slots, addresses, MaxDevices);
        return true;
    }

    bool NeighboursPart::SetWifi(WifiScan scan)
    {
        if (scan.networks.size() > MaxMasts)
        {
            scan.networks.resize(MaxMasts);
        }
        std::stable_sort(scan.networks.begin(), scan.networks.end(), BeforeInMastOrder);
        if (scan == m_scan)
        {
            return false;
        }
        m_scan = std::move(scan);
        return true;
    }

    void NeighboursPart::Build(LandContext& context, LandGeometry& out) const
    {
        const size_t first = out.blocks.size();
        BuildDevices(context, out);
        BuildMasts(context, out);
        BuildCard(context, out);
        BuildBus(context, out);
        MarkPart(out, first);
    }

    void NeighboursPart::BuildDevices(const LandContext& context, LandGeometry& out) const
    {
        const Palette& palette = PaletteFor(context.dark);
        const Signals& signals = SignalsFor(context.dark);
        const double now = static_cast<double>(context.wallUs) / 1e6;
        for (size_t slot = 0; slot < m_slots.size(); ++slot)
        {
            const auto device = std::find_if(m_devices.begin(), m_devices.end(), [&](const NetworkDevice& d) { return d.address == m_slots[slot]; });
            if (m_slots[slot].empty() || device == m_devices.end())
            {
                continue;
            }
            const Vec3 at = NetworkDevicePlace(context.district, slot);
            const bool recent = now - device->lastSeen < DeviceRecentSeconds;
            const bool warned = !device->warning.empty();
            // A red flag from Check This Device stands out, seen lately or not.
            const Vec3 color = warned ? signals.alert : recent ? (device->router ? signals.ok : signals.trace) : signals.stone;
            float top = PlaceIcon(*device, at, recent, warned, signals, out);
            if (top == 0)
            {
                const float width = device->router ? RouterWidth : DeviceSize;
                const float height = device->router ? RouterHeight : DeviceSize;
                out.blocks.push_back(Lit(Block(at.x, 0, at.z, width, height, DeviceSize, color), warned ? 0.8f : recent ? 0.45f : 0.0f));
                top = height;
                if (device->router)
                {
                    // Two antennas, as routers have.
                    for (const float dx : {-width / 3, width / 3})
                    {
                        out.blocks.push_back(Block(at.x + dx, height, at.z, AntennaWidth, AntennaHeight, AntennaWidth, signals.stone));
                    }
                    top += AntennaHeight;
                }
            }
            const std::string title = DeviceTitle(*device);
            out.labels.push_back({ShortLabel(title), at.x, at.z + DeviceLabelGap, DeviceLabelHeight, palette.subtext, recent ? 1.0f : 0.6f});
            std::string detail = device->address;
            if (!device->mac.empty())
            {
                detail += " · " + device->mac;
            }
            if (!device->model.empty() && device->model != title)
            {
                detail += "\n" + device->model;
            }
            else if (!device->vendor.empty() && device->vendor != title)
            {
                detail += "\n" + device->vendor;
            }
            if (!device->label.empty())
            {
                detail += "\nCalled “" + device->label + "” in Google Home";
            }
            if (!device->software.empty())
            {
                detail += "\nSoftware: " + device->software;
            }
            detail += std::string("\n") + (device->router ? "The router · " : "") + "on " + device->iface + " · seen " + Ago(now - device->lastSeen);
            detail += warned ? "\nRed flag: " + device->warning + " (right-click to check again)" : std::string("\nRight-click to check it");
            LandPick pick{title, detail, {at.x, top, at.z}};
            pick.uri = DeviceUriScheme + device->address;
            out.boxes.push_back({{at.x - PickHalf, 0, at.z - PickHalf}, {at.x + PickHalf, top, at.z + PickHalf}, pick});
        }
    }

    void NeighboursPart::BuildMasts(const LandContext& context, LandGeometry& out) const
    {
        const Palette& palette = PaletteFor(context.dark);
        const Signals& signals = SignalsFor(context.dark);
        auto label = [&](const std::string& text, Vec3 at, float top, float alpha) {
            LandLabel name{ShortLabel(text), at.x, at.z, MastLabelHeight, palette.subtext, alpha};
            // Above the lamp, so the bank in front stays the devices'.
            name.upright = true;
            name.y = top + MastLabelLift;
            out.labels.push_back(name);
        };
        if (m_scan.networks.empty())
        {
            if (!m_scan.problem.empty())
            {
                // Asked for, but nothing to show: one dark mast that says why.
                const Vec3 at = WifiMastPlace(context.district, 0, 1);
                const float top = ChannelPoleMin + MastLamp;
                out.blocks.push_back(Block(at.x, 0, at.z, MastWidth, ChannelPoleMin, MastWidth, signals.stone));
                out.blocks.push_back(Block(at.x, ChannelPoleMin, at.z, MastLamp, MastLamp, MastLamp, signals.stone));
                label("Wi-Fi", at, top, 0.6f);
                out.boxes.push_back({{at.x - PickHalf, 0, at.z - PickHalf}, {at.x + PickHalf, top, at.z + PickHalf}, {"Wi-Fi networks", m_scan.problem, {at.x, top, at.z}}});
            }
            return;
        }
        for (size_t i = 0; i < m_scan.networks.size(); ++i)
        {
            const WifiNetwork& network = m_scan.networks[i];
            const Vec3 at = WifiMastPlace(context.district, i, m_scan.networks.size());
            const float height = ChannelPoleMin + MastSignalReach * static_cast<float>(std::clamp(network.strength, 0, 100)) / 100.0f;
            const Vec3 lamp = network.connected ? signals.ok : Unprotected(network) ? signals.hot : signals.trace;
            const float lampTop = height + MastLamp;
            const float antenna = MastAntennaHeight(network.frequency);
            const float top = lampTop + antenna;
            out.blocks.push_back(Block(at.x, 0, at.z, MastWidth, height, MastWidth, signals.stone));
            PlaceChannelBead(at, network.frequency, context.dark, out);
            out.blocks.push_back(Lit(Block(at.x, height, at.z, MastLamp, MastLamp, MastLamp, lamp), network.connected ? 0.9f : 0.4f));
            PlaceMastAntenna(at, lampTop, network.frequency, signals.stone, out);
            label(network.ssid, at, top, network.connected ? 1.0f : 0.75f);
            out.boxes.push_back({{at.x - PickHalf, 0, at.z - PickHalf}, {at.x + PickHalf, top, at.z + PickHalf}, {network.ssid, WifiDetail(network), {at.x, top, at.z}}});
        }
    }

    void NeighboursPart::BuildCard(const LandContext& context, LandGeometry& out) const
    {
        const WifiNetwork* found = Home();
        if (found == nullptr || found->iface.empty())
        {
            return;
        }
        const WifiNetwork& home = *found;
        const Palette& palette = PaletteFor(context.dark);
        const Signals& signals = SignalsFor(context.dark);
        const Vec3 at = WifiCardPlace(context.district);
        out.blocks.push_back(Block(at.x, 0, at.z, CardPostWidth, CardPostHeight, CardPostWidth, signals.stone));
        out.blocks.push_back(Lit(Block(at.x, CardPostHeight, at.z, CardLamp, CardLamp, CardLamp, signals.ok), 0.9f));
        const float top = CardPostHeight + CardLamp;
        LandLabel name{home.iface, at.x, at.z, 0.16f, palette.subtext, 1};
        name.upright = true;
        name.y = top + MastLabelLift;
        out.labels.push_back(name);
        out.boxes.push_back({{at.x - CardLamp, 0, at.z - CardLamp}, {at.x + CardLamp, top, at.z + CardLamp},
            {home.iface, "This computer's Wi-Fi card · Up\nOn " + home.ssid, {at.x, top, at.z}}});
    }

    void NeighboursPart::BuildBus(const LandContext& context, LandGeometry& out) const
    {
        // Only the network this computer is on has a bus.
        const WifiNetwork* found = Home();
        if (found == nullptr)
        {
            return;
        }
        const WifiNetwork& home = *found;
        const District& district = context.district;
        const Vec3 color = SignalsFor(context.dark).trace;
        const float busZ = NeighbourBusZ(district);
        const Vec3 mast = WifiMastPlace(district, static_cast<size_t>(found - m_scan.networks.data()), m_scan.networks.size());
        float left = mast.x;
        float right = mast.x;
        // A drop from each device seen through the same Wi-Fi, back onto the trunk.
        for (size_t slot = 0; slot < m_slots.size(); ++slot)
        {
            const auto device = std::find_if(m_devices.begin(), m_devices.end(), [&](const NetworkDevice& d) { return d.address == m_slots[slot]; });
            if (m_slots[slot].empty() || device == m_devices.end() || home.iface.empty() || device->iface != home.iface)
            {
                continue;
            }
            const Vec3 at = NetworkDevicePlace(district, slot);
            AddPolyline(out, {{at.x, 0, at.z - DeviceSize / 2}, {at.x, 0, busZ}}, BusWidth, FlowKind::Trace, color, BusAlpha);
            left = std::min(left, at.x);
            right = std::max(right, at.x);
        }
        // This computer: from its pad past its Wi-Fi card's post, straight back
        // between the two middle islands, then through the gap between two
        // devices nearest the middle.
        const Vec3 station = LocalStationCenter(district);
        const float start = NetworkDevicePlace(district, 0).x;
        const float steps = std::floor((start - station.x) / DeviceStep);
        const float gapX = start - steps * DeviceStep - DeviceStep / 2;
        const float approachZ = RiverNearEdge(district) + BusApproachGap;
        AddPolyline(out,
            {{station.x, 0, station.z - LocalScale().padDepth / 2}, {station.x, 0, approachZ}, {gapX, 0, approachZ}, {gapX, 0, busZ}}, BusWidth,
            FlowKind::Trace, color, BusAlpha);
        left = std::min(left, gapX);
        right = std::max(right, gapX);
        // The trunk, and up to the mast.
        AddPolyline(out, {{left, 0, busZ}, {right, 0, busZ}}, BusWidth, FlowKind::Trace, color, BusAlpha);
        AddPolyline(out, {{mast.x, 0, busZ}, {mast.x, 0, mast.z}}, BusWidth, FlowKind::Trace, color, BusAlpha);
    }
}
