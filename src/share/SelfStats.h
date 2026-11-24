#pragma once

// What this machine tells the ones watching it, in the same steps the
// landscape quantizes to, so numbers that do not visibly move send nothing.

#include "Net.h"
#include "Peer.h"
#include "ServiceCatalog.h"
#include "SystemMonitor.h"

#include <vector>

namespace Gibson
{
    // CPU moves in 5% steps, memory and each disk in 1% of their size.
    constexpr int CpuStepPercent = 5;
    constexpr int FillStepPercent = 1;

    // A number must move this many steps from what was last sent before it
    // is worth sending again, so noise around a step boundary costs nothing.
    constexpr int SendThresholdSteps = 2;

    PeerStats StatsFromSnapshot(const SystemSnapshot& snapshot);

    // The ports it listens on (from the snapshot), and those of services
    // installed here but not running (`installedPorts`, sorted), in `stats.ports`.
    void ApplyPorts(PeerStats& stats, const SystemSnapshot& snapshot, const std::vector<int>& installedPorts);

    // Who listens on each port in `stats.ports` (ApplyPorts) that has a
    // process or a service to name: the process, and the service `services`
    // takes the port for (by its number and command, else its process or user).
    // Users are not told. A service that must see the command is named only
    // when this machine's listener matches, so peers hear that it is running.
    std::vector<PeerPortName> PortNames(const PeerStats& stats, const SystemSnapshot& snapshot, const ServiceCatalog& services);

    // Whether `next` differs enough from `sent`: never sent, a different
    // machine shape (cores, memory size, disks), or a number moved a threshold.
    bool WorthSending(const PeerStats& sent, const PeerStats& next);

    // The CPU temperature watchers are told, in 5 °C steps, from `celsius` (0: none): it
    // moves only when the reading is a whole step away from what was told, so a
    // reading on a step's edge does not send every second.
    constexpr int CpuTempStep = 5;
    int SteppedCpuTemp(int told, double celsius);

    class ShareService;

    // Hands each snapshot on to the computers watching this one, as the
    // functions above shape it: the stats when they moved enough, the names
    // on the ports when a listener came or went, and the services installed
    // here (looked for at most once a minute, and only while watched).
    // This computer's interfaces for NETLINKS: each link of the snapshot (at most
    // MaxPeerLinks) with its IPv4 address from `ifaces`, Wi-Fi, wired or VPN.
    std::vector<PeerLink> LinksFromSnapshot(const SystemSnapshot& snapshot, const std::vector<Iface>& ifaces);

    class SelfStatsFeed
    {
    public:
        // `shareLinks` off (low power mode): this computer's interfaces are not
        // read or told, and the paired computers are told it has none to show.
        void Publish(ShareService& service, const SystemSnapshot& snapshot, const ServiceCatalog& services, bool shareLinks = true);

    private:
        PeerStats m_sent;
        // The links as last read, and when their addresses were: they are read
        // again (getifaddrs) only when a link comes, goes or changes, or a minute on.
        std::vector<NetLink> m_links;
        double m_linksReadAt{};
        int m_celsius{};
        std::vector<int> m_installedPorts;
        double m_installedCheckedAt{};
    };
}
