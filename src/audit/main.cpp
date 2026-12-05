// gibson-audit: the network exposure audit from a terminal, the same checks the
// desktop runs. It reads the neighbour table (the devices this computer has
// talked to), lays your inventory over them, reads each device's facts
// non-destructively, and runs the data-driven checks in data/audit. It never
// logs in, sends a password, or an exploit.
//
//   gibson-audit              audit every device on the local network
//   gibson-audit <ip>...      audit only those addresses
//   gibson-audit list         list the loaded checks (consult, no network)
//   gibson-audit devices      list the devices seen and your inventory notes

#include "DeviceInfo.h"
#include "DeviceInventory.h"
#include "DeviceRisk.h"
#include "ExePath.h"
#include "ExposureCheck.h"
#include "NeighbourScan.h"
#include "Net.h"
#include "PortCheck.h"
#include "SecurityChecks.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
    using namespace Gibson;

    constexpr int ConnectTimeoutMs = 600;
    constexpr int ReadTimeoutMs = 1200;

    const char* StatusWord(CheckStatus s)
    {
        return s == CheckStatus::Vulnerable ? "VULNERABLE" : s == CheckStatus::Unverified ? "unverified" : "clear";
    }

    // The devices to audit: the neighbour table (minus this computer's own
    // addresses), or exactly the addresses given, each enriched like the desktop.
    std::vector<NetworkDevice> Discover(const std::vector<std::string>& only, const std::vector<InventoryEntry>& inventory)
    {
        const NeighbourTable table = ReadNeighbourTable();
        const std::vector<Iface> ifaces = LocalInterfaces(false);
        std::vector<std::string> prefixes;
        for (const NeighbourEntry& entry : table.entries)
        {
            if (!IsLocallyAdministered(entry.mac))
            {
                prefixes.push_back(MacPrefix(entry.mac));
            }
        }
        const std::map<std::string, std::string> vendors = LookUpVendors(prefixes);
        std::vector<NetworkDevice> devices;
        for (const NeighbourEntry& entry : table.entries)
        {
            if (IsOwnAddress(entry.address, ifaces))
            {
                continue;
            }
            const std::string address = FormatIpv4(entry.address);
            if (!only.empty() && std::find(only.begin(), only.end(), address) == only.end())
            {
                continue;
            }
            NetworkDevice device;
            device.address = address;
            device.mac = entry.mac;
            device.iface = entry.iface;
            device.router = std::find(table.gateways.begin(), table.gateways.end(), entry.address) != table.gateways.end();
            if (IsLocallyAdministered(entry.mac))
            {
                device.vendor = "private address";
            }
            else if (const auto v = vendors.find(MacPrefix(entry.mac)); v != vendors.end())
            {
                device.vendor = v->second;
            }
            device.name = LookUpName(entry.address);
            if (const DeviceKind kind = KindOfDevice(device); kind == DeviceKind::Tv || kind == DeviceKind::Speaker)
            {
                const DeviceIdentity id = LookUpIdentity(entry.address);
                device.model = id.model;
                device.software = id.software;
                device.label = id.label;
            }
            ApplyInventory(inventory, device);
            devices.push_back(std::move(device));
        }
        // Any address given but not in the table is still audited.
        for (const std::string& address : only)
        {
            if (std::none_of(devices.begin(), devices.end(), [&](const NetworkDevice& d) { return d.address == address; }))
            {
                NetworkDevice device;
                device.address = address;
                ApplyInventory(inventory, device);
                devices.push_back(std::move(device));
            }
        }
        return devices;
    }

    int ListChecks()
    {
        const std::vector<SecurityCheck> checks = LoadChecks(CheckFolders());
        std::printf("%zu checks loaded:\n", checks.size());
        for (const SecurityCheck& c : checks)
        {
            std::printf("  %-16s [%-8s] %s\n", c.cve.c_str(), c.severity.c_str(), c.title.c_str());
        }
        return 0;
    }

    int ListDevices(const std::vector<InventoryEntry>& inventory)
    {
        const std::vector<NetworkDevice> devices = Discover({}, inventory);
        std::printf("%zu devices on the network:\n", devices.size());
        for (const NetworkDevice& d : devices)
        {
            std::printf("  %-16s %-18s %s%s%s\n", d.address.c_str(), d.mac.c_str(),
                (d.name.empty() ? d.vendor : d.name).c_str(), d.model.empty() ? "" : " · ", d.model.c_str());
        }
        return 0;
    }

    int Run(const std::vector<std::string>& only)
    {
        const std::vector<InventoryEntry> inventory = LoadInventory(InventoryFolders());
        const std::vector<SecurityCheck> checks = LoadChecks(CheckFolders());
        const std::vector<NetworkDevice> devices = Discover(only, inventory);
        auto never = [] { return false; };
        int exposed = 0;
        for (const NetworkDevice& device : devices)
        {
            const uint32_t ip = ParseIpv4(device.address);
            const std::vector<uint16_t> open = OpenTcpPorts(ip, CheckedPorts(), ConnectTimeoutMs, never);
            const std::vector<Exposure> exposures = CheckExposure(ip, open, ReadTimeoutMs, never);
            DeviceAssessment ports = AssessDevice(KindOfDevice(device), open, exposures);
            CheckProbes probes;
            probes.portOpen = [&](uint16_t p) { return std::find(open.begin(), open.end(), p) != open.end(); };
            probes.banner = [&](uint16_t p) { return ReadBanner(ip, p, ReadTimeoutMs); };
            probes.http = [&](uint16_t p, const std::string& path) { return HttpGet(ip, p, path, ReadTimeoutMs); };
            probes.adbState = [&] { return AdbState(ip, ReadTimeoutMs); };
            probes.webNoLogin = [&](uint16_t p) { return WebWithoutLogin(ip, p, ReadTimeoutMs) ? std::optional<std::string>{"yes"} : std::nullopt; };
            const std::vector<CheckResult> results = RunChecks(checks, device, open, probes);
            const bool anyRed = ports.red || std::any_of(results.begin(), results.end(), [](const CheckResult& r) { return r.status == CheckStatus::Vulnerable; });
            exposed += anyRed ? 1 : 0;
            std::printf("%s %-16s %s%s%s\n", anyRed ? "[!]" : "   ", device.address.c_str(),
                (device.name.empty() ? DeviceKindName(KindOfDevice(device)) : device.name).c_str(), device.model.empty() ? "" : " · ", device.model.c_str());
            if (ports.red)
            {
                std::printf("        exposure: %s\n", ports.warning.c_str());
            }
            for (const CheckResult& r : results)
            {
                const std::string severity = r.check.severity.empty() ? "medium" : r.check.severity;
                std::printf("        %-11s [%-8s] %s%s\n", StatusWord(r.status), severity.c_str(), r.check.cve.c_str(),
                    r.status == CheckStatus::Unverified && !r.check.manual.empty() ? ("  (" + r.check.manual + ")").c_str() : "");
            }
        }
        std::printf("\n%d of %zu devices have a red flag. This reads only what is open; it cannot see a device's traffic or firmware, so no flag is not a clean bill.\n",
            exposed, devices.size());
        return 0;
    }
}

int main(int argc, char** argv)
{
    Gibson::UseBundledGioModules();
    std::vector<std::string> args(argv + 1, argv + argc);
    if (!args.empty() && (args[0] == "list" || args[0] == "--list"))
    {
        return ListChecks();
    }
    if (!args.empty() && args[0] == "devices")
    {
        return ListDevices(LoadInventory(InventoryFolders()));
    }
    std::vector<std::string> only;
    for (const std::string& arg : args)
    {
        if (arg == "run")
        {
            continue;
        }
        if (ParseIpv4(arg) == 0)
        {
            std::fprintf(stderr, "gibson-audit: not an IPv4 address: %s\n", arg.c_str());
            return 64;
        }
        only.push_back(arg);
    }
    return Run(only);
}
