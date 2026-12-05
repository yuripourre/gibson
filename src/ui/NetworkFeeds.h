#pragma once

// What is around this computer on its network, each while its option is on
// (scan-devices, scan-wifi): the devices on the local network and the Wi-Fi
// networks in range, found on threads of their own and shown in the landscape.

#include "DeviceRisk.h"
#include "FeedThread.h"
#include "DeviceInventory.h"
#include "SecurityChecks.h"
#include "Neighbours.h"

#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    class AppContext;
    struct PeerView;

    // Leaves out of `devices` the other computers running Gibson: their addresses,
    // every address of the interfaces they told (NETLINKS), and, for an older one
    // that tells none, any device of the same name as the one at its address.
    void FoldPeers(std::vector<NetworkDevice>& devices, const std::vector<PeerView>& peers);

    // The devices on the local network: the neighbour table every 30 s, a
    // gentle sweep that fills it every 10 min, names and makers looked up.
    class NetworkDevicesFeed
    {
    public:
        explicit NetworkDevicesFeed(AppContext& app);
        void SetOn(bool on);
        // Check This Device: tries its ports (a thread of its own), shows the
        // report, and keeps any red flag on it until it is checked again.
        // `uri` is the device's gibson-device:// uri.
        void Check(const std::string& uri);
        // The same check, of a paired computer heard at `address`. A Gibson peer is
        // a computer, so open ports are judged that way. The report is a dialog;
        // peers are not on the device bank, so nothing is marked there.
        void ScanPeer(const std::string& name, const std::string& address);
        // Audits every device on the bank (not this computer, not paired Gibsons)
        // for exposure, shows each red flag as it goes, and ends with a report.
        void AuditAll();

    private:
        // The non-destructive assessment of one device (ports + exposure probes).
        // `asComputer` judges the ports as a computer's (a Gibson peer) rather than
        // guessing from the name.
        DeviceAssessment Assess(const NetworkDevice& device, const std::function<bool()>& stopping, bool asComputer = false);
        // Keeps or clears a device's red flag by what the assessment found.
        void Keep(const NetworkDevice& device, const DeviceAssessment& assessment);
        // The devices as found, with the other Gibsons left out and the red flags on.
        void Show(std::vector<NetworkDevice> devices);

        AppContext& m_app;
        FeedThread m_thread;
        FeedThread m_check;
        // What is shown now (main loop).
        std::vector<NetworkDevice> m_devices;
        // Red flags by MAC (else address), from Check This Device.
        std::map<std::string, std::string> m_warnings;
        // The data-driven CVE/exposure checks (data/audit/*.json), loaded once.
        std::vector<SecurityCheck> m_checks;
        bool m_checksLoaded{};
        std::vector<InventoryEntry> m_inventory;
        bool m_inventoryLoaded{};
    };

    // The Wi-Fi networks in range, read every 30 s, the adapters asked to
    // look again every 2 min.
    class WifiFeed
    {
    public:
        explicit WifiFeed(AppContext& app);
        void SetOn(bool on);

    private:
        AppContext& m_app;
        FeedThread m_thread;
    };
}
