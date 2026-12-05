#pragma once

// What is around this computer on its network, both off until asked, on the
// river's near bank:
//   devices   a small block per device on the local network, in a row left of
//             the network lamp posts, the router first; one whose name matches
//             a rule in data/devices stands as that model (an iPhone as itself,
//             any other phone as the Nokia)
//   wifi      a mast per Wi-Fi network in range at the water's edge, in order of
//             their names, taller for a stronger signal, the one this computer is on
//             lit green; a stone antenna on the lamp for the band (one tall bar at
//             2.4 GHz, two at 5, three short at 6) and a bead on the pole for the
//             channel at a fixed height for that channel number (blue at 2.4 GHz,
//             gold at 5 and 6; pole at least the full ladder)
//   card      this computer's Wi-Fi card's lamp post, moved from the bank to just
//             behind its pad
//   bus       a trace from each device seen on that Wi-Fi, and from that card, to
//             the mast of the network they are all on

#include "LandPart.h"
#include "Neighbours.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Where device `slot` stands: left of the first lamp post, a step further for each.
    Vec3 NetworkDevicePlace(const District& district, size_t slot);
    // Where mast `index` of `count` stands: in a row at the water's edge,
    // centred on the district (the masts in order of their names, left to right).
    Vec3 WifiMastPlace(const District& district, size_t index, size_t count);
    // The order masts stand in: by name, ignoring case, hidden networks last.
    bool BeforeInMastOrder(const WifiNetwork& a, const WifiNetwork& b);
    // The bus's trunk, between the masts and the devices (z).
    float NeighbourBusZ(const District& district);
    // Where this computer's Wi-Fi card's lamp post stands: just behind its pad,
    // in the middle, where the trace to the mast leaves.
    Vec3 WifiCardPlace(const District& district);
    // What a device's box answers to (its right-click menu): gibson-device://<address>.
    inline constexpr const char* DeviceUriScheme = "gibson-device://";
    // A device seen this recently is lit.
    inline constexpr double DeviceRecentSeconds = 300;

    class NeighboursPart : public LandPart
    {
    public:
        static constexpr size_t MaxDevices = 24;
        static constexpr size_t MaxMasts = 16;

        // False when these are what it already shows. Empty draws nothing.
        bool SetDevices(std::vector<NetworkDevice> devices);
        // False when it is what it already shows. Nothing and no problem draws nothing.
        bool SetWifi(WifiScan scan);

        void Update(const SystemSnapshot&, LandContext&) override {}
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }

    private:
        void BuildDevices(const LandContext& context, LandGeometry& out) const;
        void BuildMasts(const LandContext& context, LandGeometry& out) const;
        void BuildCard(const LandContext& context, LandGeometry& out) const;
        void BuildBus(const LandContext& context, LandGeometry& out) const;

        std::vector<NetworkDevice> m_devices;
        // Addresses by place (AssignSlots), so a device keeps its spot.
        std::vector<std::string> m_slots;
        // The networks in mast order (BeforeInMastOrder).
        WifiScan m_scan;
        // The one this computer is on, in m_scan; null when none.
        const WifiNetwork* Home() const;
    };

    // A device's name to show: its name, else its maker, else its address.
    std::string DeviceTitle(const NetworkDevice& device);
    // "Signal 72% · 5 GHz, channel 36 · WPA2" and the access points.
    std::string WifiDetail(const WifiNetwork& network);
}
