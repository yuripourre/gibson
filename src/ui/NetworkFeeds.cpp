#include "NetworkFeeds.h"

#include "AppContext.h"
#include "DeviceInfo.h"
#include "DeviceInventory.h"
#include "DeviceRisk.h"
#include "FrameLoop.h"
#include "NeighbourScan.h"
#include "PortCheck.h"
#include "SecurityChecks.h"
#include "Sharing.h"
#include "WifiScan.h"
#include "Window.h"
#include "parts/NeighbourParts.h"
#include "probes/LinkProbe.h"
#include "sharing/ShareNotifier.h"

#include <glib.h>

#include <algorithm>
#include <map>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr int TableEverySeconds = 30;
        constexpr double SweepEverySeconds = 600;
        // The kernel's ARP answers come within this after the sweep.
        constexpr int AfterSweepSeconds = 3;
        constexpr int SweepPerSecond = 20;
        constexpr double NameKeptSeconds = 3600;
        constexpr double ForgottenAfterSeconds = 3600;
        constexpr int WifiEverySeconds = 30;
        constexpr int WifiScanEveryReads = 4;
        // How long a port has to answer Check This Device.
        constexpr int CheckTimeoutMs = 600;
        // A probe that reads a banner waits a little longer than a bare connect.
        constexpr int ExposureTimeoutMs = 1200;

        // The audit's summary report and its title.
        std::string AuditReport(const std::vector<std::pair<NetworkDevice, DeviceAssessment>>& results)
        {
            size_t red = 0;
            std::string body;
            for (const auto& [device, assessment] : results)
            {
                if (assessment.red)
                {
                    ++red;
                }
                body += (assessment.red ? "[!] " : "    ") + DeviceTitle(device) + " (" + device.address + ")\n";
                if (assessment.red)
                {
                    body += "        " + assessment.warning + "\n";
                }
            }
            std::string head = "Audited " + std::to_string(results.size()) + (results.size() == 1 ? " device" : " devices") + " on your network.\n";
            head += red == 0 ? "Nothing on them is exposed to the network in a way this check can see.\n\n"
                             : std::to_string(red) + (red == 1 ? " has" : " have") + " a red flag (see [!] below).\n\n";
            return head + body +
                   "\nThis connects to each device and reads what its services offer. It never logs in or sends a password, so it "
                   "shows only what is open, not whether a device is truly safe: it cannot see a device's own traffic or its firmware. "
                   "Fix a red flag by updating the device, turning off the service (ADB/developer options, remote access), setting a "
                   "password, or moving the device to a guest network so it cannot reach your computers.";
        }

        std::string AuditTitle(const std::vector<std::pair<NetworkDevice, DeviceAssessment>>& results)
        {
            const size_t red = std::count_if(results.begin(), results.end(), [](const auto& r) { return r.second.red; });
            return red == 0 ? "No exposed devices found" : std::to_string(red) + (red == 1 ? " device" : " devices") + " exposed";
        }

        // A device's red flag follows its MAC across new addresses; else its address.
        std::string DeviceKey(const NetworkDevice& device)
        {
            return device.mac.empty() ? device.address : device.mac;
        }

        double WallNow()
        {
            return static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        }

        void Redraw(AppContext& app)
        {
            if (app.frames != nullptr)
            {
                app.frames->Ambient();
                app.frames->Invalidate();
            }
        }

        // What the devices thread keeps between passes.
        struct DeviceMemory
        {
            std::map<uint32_t, NetworkDevice> seen;
            std::map<uint32_t, double> namedAt;
            std::map<uint32_t, double> identifiedAt;
            std::map<std::string, std::string> vendors;
            std::set<std::string> askedVendors;
            double sweptAt{-SweepEverySeconds};
        };

        std::vector<NetworkDevice> Pass(DeviceMemory& memory, const FeedThread::Wait& wait, const FeedThread::Stopping& stopping, bool& go)
        {
            double now = WallNow();
            if (now - memory.sweptAt >= SweepEverySeconds)
            {
                memory.sweptAt = now;
                for (const Iface& iface : LocalInterfaces(false))
                {
                    if (ShowLink(iface.name))
                    {
                        SendDiscardProbes(SweepTargets(iface), SweepPerSecond, stopping);
                    }
                }
                if (!wait(AfterSweepSeconds))
                {
                    go = false;
                    return {};
                }
                now = WallNow();
            }
            const NeighbourTable table = ReadNeighbourTable();
            // The makers of prefixes not asked about yet, all at once (one read of the list).
            std::vector<std::string> prefixes;
            for (const NeighbourEntry& entry : table.entries)
            {
                const std::string prefix = MacPrefix(entry.mac);
                if (!IsLocallyAdministered(entry.mac) && memory.askedVendors.insert(prefix).second)
                {
                    prefixes.push_back(prefix);
                }
            }
            for (auto& [prefix, vendor] : LookUpVendors(prefixes))
            {
                memory.vendors[prefix] = std::move(vendor);
            }
            for (const NeighbourEntry& entry : table.entries)
            {
                if (stopping())
                {
                    go = false;
                    return {};
                }
                NetworkDevice& device = memory.seen[entry.address];
                device.address = FormatIpv4(entry.address);
                device.mac = entry.mac;
                device.iface = entry.iface;
                device.router = std::find(table.gateways.begin(), table.gateways.end(), entry.address) != table.gateways.end();
                device.lastSeen = now;
                if (IsLocallyAdministered(entry.mac))
                {
                    device.vendor = "private address";
                }
                else if (const auto vendor = memory.vendors.find(MacPrefix(entry.mac)); vendor != memory.vendors.end())
                {
                    device.vendor = vendor->second;
                }
                const auto named = memory.namedAt.find(entry.address);
                if (named == memory.namedAt.end() || now - named->second >= NameKeptSeconds)
                {
                    memory.namedAt[entry.address] = now;
                    device.name = LookUpName(entry.address);
                }
                // A TV or a cast device says what it is and runs, as it does to the Google Home app.
                const DeviceKind kind = KindOfDevice(device);
                const auto identified = memory.identifiedAt.find(entry.address);
                if ((kind == DeviceKind::Tv || kind == DeviceKind::Speaker) &&
                    (identified == memory.identifiedAt.end() || now - identified->second >= NameKeptSeconds))
                {
                    memory.identifiedAt[entry.address] = now;
                    const DeviceIdentity identity = LookUpIdentity(entry.address);
                    device.model = identity.model;
                    device.software = identity.software;
                    device.label = identity.label;
                }
            }
            std::erase_if(memory.seen, [&](const auto& item) { return now - item.second.lastSeen >= ForgottenAfterSeconds; });
            std::erase_if(memory.namedAt, [&](const auto& item) { return !memory.seen.contains(item.first); });
            std::erase_if(memory.identifiedAt, [&](const auto& item) { return !memory.seen.contains(item.first); });
            std::vector<NetworkDevice> devices;
            for (const auto& [address, device] : memory.seen)
            {
                devices.push_back(device);
            }
            // The router first, then by address (the map's order).
            std::stable_partition(devices.begin(), devices.end(), [](const NetworkDevice& device) { return device.router; });
            return devices;
        }
    }

    NetworkDevicesFeed::NetworkDevicesFeed(AppContext& app)
        : m_app{app}
    {
    }

    void NetworkDevicesFeed::SetOn(bool on)
    {
        if (on == m_thread.Running())
        {
            return;
        }
        if (!on)
        {
            m_thread.Stop();
            m_app.landscape.SetNetworkDevices({});
            Redraw(m_app);
            return;
        }
        m_thread.Start([this](const FeedThread::Wait& wait, const FeedThread::Stopping& stopping, const FeedThread::Deliver& deliver) {
            DeviceMemory memory;
            bool go = true;
            while (go)
            {
                std::vector<NetworkDevice> devices = Pass(memory, wait, stopping, go);
                if (!go)
                {
                    return;
                }
                deliver([this, devices = std::move(devices)]() mutable { Show(std::move(devices)); });
                go = wait(TableEverySeconds);
            }
        });
    }

    void FoldPeers(std::vector<NetworkDevice>& devices, const std::vector<PeerView>& peers)
    {
        std::set<std::string> addresses;
        std::set<std::string> names;
        for (const PeerView& peer : peers)
        {
            if (peer.self)
            {
                continue;
            }
            addresses.insert(peer.address);
            for (const PeerLink& link : peer.links)
            {
                if (!link.address.empty())
                {
                    addresses.insert(link.address);
                }
            }
            // An older Gibson does not tell its interfaces: its others answer to the same name.
            for (const NetworkDevice& device : devices)
            {
                if (device.address == peer.address && !device.name.empty())
                {
                    names.insert(device.name);
                }
            }
        }
        addresses.erase("");
        std::erase_if(devices, [&](const NetworkDevice& device) { return addresses.contains(device.address) || names.contains(device.name); });
    }

    void NetworkDevicesFeed::Show(std::vector<NetworkDevice> devices)
    {
        // Your own notes (data/devices/*.json) lay over what was found, so a
        // device with no model still gets one for the version checks to match.
        if (!m_inventoryLoaded)
        {
            m_inventory = LoadInventory(InventoryFolders());
            m_inventoryLoaded = true;
        }
        for (NetworkDevice& device : devices)
        {
            ApplyInventory(m_inventory, device);
        }
        // The other Gibsons have islands of their own, with all their interfaces.
        if (m_app.sharing != nullptr)
        {
            FoldPeers(devices, m_app.sharing->Directory().All());
        }
        for (NetworkDevice& device : devices)
        {
            const auto flag = m_warnings.find(DeviceKey(device));
            device.warning = flag == m_warnings.end() ? std::string() : flag->second;
        }
        m_devices = devices;
        m_app.landscape.SetNetworkDevices(std::move(devices));
        Redraw(m_app);
    }

    DeviceAssessment NetworkDevicesFeed::Assess(const NetworkDevice& device, const std::function<bool()>& stopping, bool asComputer)
    {
        const uint32_t ip = ParseIpv4(device.address);
        const std::vector<uint16_t> open = OpenTcpPorts(ip, CheckedPorts(), CheckTimeoutMs, stopping);
        if (stopping())
        {
            return {};
        }
        const std::vector<Exposure> exposures = CheckExposure(ip, open, ExposureTimeoutMs, stopping);
        DeviceAssessment assessment = AssessDevice(asComputer ? DeviceKind::Computer : KindOfDevice(device), open, exposures);
        if (stopping())
        {
            return assessment;
        }
        // The data-driven checks (data/audit/*.json): loaded once, read-only probes.
        if (!m_checksLoaded)
        {
            m_checks = LoadChecks(CheckFolders());
            m_checksLoaded = true;
        }
        CheckProbes probes;
        probes.portOpen = [&](uint16_t port) { return std::find(open.begin(), open.end(), port) != open.end(); };
        probes.banner = [&](uint16_t port) { return ReadBanner(ip, port, ExposureTimeoutMs); };
        probes.http = [&](uint16_t port, const std::string& path) { return HttpGet(ip, port, path, ExposureTimeoutMs); };
        probes.adbState = [&] { return AdbState(ip, ExposureTimeoutMs); };
        probes.webNoLogin = [&](uint16_t port) { return WebWithoutLogin(ip, port, ExposureTimeoutMs) ? std::optional<std::string>{"yes"} : std::nullopt; };
        for (const CheckResult& result : RunChecks(m_checks, device, open, probes))
        {
            const bool vulnerable = result.status == CheckStatus::Vulnerable;
            PortFinding finding;
            finding.port = result.check.read.port;
            finding.verdict = vulnerable ? PortVerdict::RedFlag : PortVerdict::WorthALook;
            const std::string severity = result.check.severity.empty() ? "medium" : result.check.severity;
            finding.service = result.check.cve + " [" + severity + "]" + (result.check.title.empty() ? "" : " — " + result.check.title);
            finding.why = vulnerable ? result.check.advice : ("version not readable from outside — " + result.check.manual);
            if (!result.check.references.empty())
            {
                finding.why += " [" + result.check.references.front() + "]";
            }
            assessment.findings.insert(assessment.findings.begin(), std::move(finding));
            if (vulnerable)
            {
                assessment.red = true;
                assessment.warning += (assessment.warning.empty() ? "" : "; ") + result.check.cve;
            }
        }
        return assessment;
    }

    void NetworkDevicesFeed::Keep(const NetworkDevice& device, const DeviceAssessment& assessment)
    {
        if (assessment.red)
        {
            m_warnings[DeviceKey(device)] = assessment.warning;
        }
        else
        {
            m_warnings.erase(DeviceKey(device));
        }
    }

    void NetworkDevicesFeed::AuditAll()
    {
        if (m_check.Running())
        {
            return;
        }
        std::vector<NetworkDevice> devices = m_devices;
        m_check.Start([this, devices](const FeedThread::Wait&, const FeedThread::Stopping& stopping, const FeedThread::Deliver& deliver) {
            std::vector<std::pair<NetworkDevice, DeviceAssessment>> results;
            for (const NetworkDevice& device : devices)
            {
                if (stopping())
                {
                    return;
                }
                DeviceAssessment assessment = Assess(device, stopping);
                // Show each red flag on the bank as it is found.
                deliver([this, device, assessment] {
                    Keep(device, assessment);
                    Show(m_devices);
                });
                results.emplace_back(device, std::move(assessment));
            }
            deliver([this, results] {
                m_check.Stop();
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, AuditTitle(results), AuditReport(results), {"Close"}, nullptr, [](int) {});
            });
        });
    }

    void NetworkDevicesFeed::ScanPeer(const std::string& name, const std::string& address)
    {
        if (address.empty())
        {
            return;
        }
        if (m_check.Running())
        {
            ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "A scan is already running",
                "Wait for it to finish, then scan this computer.", {"Close"}, nullptr, [](int) {});
            return;
        }
        NetworkDevice device;
        device.address = address;
        device.name = name;
        m_check.Start([this, device](const FeedThread::Wait&, const FeedThread::Stopping& stopping, const FeedThread::Deliver& deliver) {
            const DeviceAssessment assessment = Assess(device, stopping, true);
            if (stopping())
            {
                return;
            }
            deliver([this, device, assessment] {
                m_check.Stop();
                const std::string who = device.name.empty() ? device.address : device.name;
                const std::string title = (assessment.red ? "Red flags on " : "No red flags on ") + who;
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, title, DeviceReport(device, assessment), {"Close"}, nullptr, [](int) {});
            });
        });
    }

    void NetworkDevicesFeed::Check(const std::string& uri)
    {
        if (!uri.starts_with(DeviceUriScheme) || m_check.Running())
        {
            return;
        }
        const std::string address = uri.substr(std::string_view(DeviceUriScheme).size());
        const auto found = std::find_if(m_devices.begin(), m_devices.end(), [&](const NetworkDevice& d) { return d.address == address; });
        if (found == m_devices.end())
        {
            return;
        }
        const NetworkDevice device = *found;
        m_check.Start([this, device](const FeedThread::Wait&, const FeedThread::Stopping& stopping, const FeedThread::Deliver& deliver) {
            const DeviceAssessment assessment = Assess(device, stopping);
            if (stopping())
            {
                return;
            }
            deliver([this, device, assessment] {
                m_check.Stop();
                Keep(device, assessment);
                Show(m_devices);
                const std::string title =
                    (assessment.red ? "Red flags on " : "No red flags on ") + DeviceTitle(device);
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, title, DeviceReport(device, assessment), {"Close"}, nullptr, [](int) {});
            });
        });
    }

    WifiFeed::WifiFeed(AppContext& app)
        : m_app{app}
    {
    }

    void WifiFeed::SetOn(bool on)
    {
        if (on == m_thread.Running())
        {
            return;
        }
        if (!on)
        {
            m_thread.Stop();
            m_app.landscape.SetWifi({});
            Redraw(m_app);
            return;
        }
        m_thread.Start([this](const FeedThread::Wait& wait, const FeedThread::Stopping&, const FeedThread::Deliver& deliver) {
            int reads = 0;
            WifiScan last;
            bool first = true;
            do
            {
                WifiScan scan = ScanWifi(reads++ % WifiScanEveryReads == 0);
                if (first || scan != last)
                {
                    first = false;
                    last = scan;
                    deliver([this, scan = std::move(scan)]() mutable {
                        m_app.landscape.SetWifi(std::move(scan));
                        Redraw(m_app);
                    });
                }
            } while (wait(WifiEverySeconds));
        });
    }
}
