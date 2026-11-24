#pragma once

#include "VideoMemory.h"

#include <glib.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    struct Socket
    {
        std::string remote;
        int remotePort{};
        int localPort{};
        // Established, or still connecting (SYN_SENT / SYN_RECV).
        bool established{};
        bool outgoing{};
        uint64_t inode{};
        // From /proc/pid/comm and the parent app unit under app.slice or session.slice.
        std::string process;
        std::string app;
    };

    // Who listens on a port: the process, or, when its files cannot be read
    // (it belongs to another user, root say), only the user it runs as.
    // `command` is the program, the folder it was started in and its
    // arguments, so a service can tell itself from another program on its port.
    struct ListenerOwner
    {
        std::string process;
        std::string user;
        std::string command{};
    };

    struct Disk
    {
        std::string path;
        double total{};
        double used{};
        // Bytes per second read plus written on its device.
        double ioRate{};
    };

    // A network interface worth showing (not loopback, bridges or veths).
    struct NetLink
    {
        std::string name;
        bool up{};
        // A WireGuard or tun interface.
        bool vpn{};
        // Errors and drops since the previous snapshot, both ways.
        uint64_t errors{};
        uint64_t drops{};
        // A Wi-Fi card.
        bool wireless{};
    };

    // A Claude Code session running in a terminal, from the file it keeps
    // about itself (~/.claude/sessions/<pid>.json).
    struct ClaudeSession
    {
        std::string pid;
        // busy while it works, waiting while it asks something, anything
        // else ("idle", "shell") once its turn is done.
        std::string status;
        // When `status` last changed, in milliseconds since the epoch.
        int64_t statusChangedMs{};
        std::string cwd;
        // The name it goes by, sometimes the title it gives its terminal.
        std::string name;

        bool operator==(const ClaudeSession&) const = default;
    };

    // An app, or a service of the session: one cgroup under the user's
    // manager, with everything it started.
    struct RunningApp
    {
        std::string name;
        double memory{};
        // Cores' worth busy (1 = one core flat out).
        float cpu{};
        int processes{};
        // Its desktop id when a launcher started it as an app (it has
        // windows to bring forward); empty for services.
        std::string desktopId{};
        // The command in the foreground of a terminal, when every session
        // it owns is running that same command (a shell does not count).
        std::string foreground{};
        // A picture found beside the process, when the launcher has none.
        std::string iconFile{};
        // The Claude Code sessions in a terminal's tabs.
        std::vector<ClaudeSession> claude{};
    };

    // One system service (a *.service unit): installed or only loaded, running or not.
    struct SystemService
    {
        // The unit without its ".service" suffix ("docker").
        std::string name;
        std::string description;
        // active, inactive, failed, activating, deactivating.
        std::string active;
        // running, dead, exited, and the other sub-states.
        std::string sub;
        // enabled, disabled, static, masked, transient, and the other file states.
        std::string fileState;
    };

    // A Docker or podman container, from its cgroup.
    struct RunningContainer
    {
        std::string name;
        std::string image;
        // "docker" or "podman".
        std::string engine;
        double memory{};
        float cpu{};
        int processes{};
    };

    struct SystemSample;

    // One second of the machine, from /proc only.
    struct SystemSnapshot
    {
        double memTotal{};
        double memUsed{};
        double swapTotal{};
        double swapUsed{};
        // Share of the last 10 s some task stalled waiting on memory, CPU or
        // I/O (0..100).
        double memPressure{};
        double cpuPressure{};
        double ioPressure{};
        // Processes the kernel killed for memory since the previous snapshot.
        int oomKills{};
        // The CPU package in °C (0 when unknown), and whether it throttled
        // since the previous snapshot.
        double packageTemp{};
        bool throttling{};

        // Busy fraction per core (0..1) and overall.
        std::vector<float> cores;
        float cpu{};

        // Bytes per second over all interfaces but loopback.
        double rxRate{};
        double txRate{};
        // TCP events since the previous snapshot (/proc/net/snmp).
        int activeOpens{};
        int passiveOpens{};
        int attemptFails{};
        int resets{};
        // Non-loopback TCP sockets that are connected or connecting.
        std::vector<Socket> sockets;
        // Ports something listens on, and those of them other machines can reach.
        std::vector<int> listening;
        std::vector<int> exposed;
        // Who listens on each of `listening`, where it could be found.
        std::map<int, ListenerOwner> listenerOwners;
        // Share of TCP segments sent that were retransmissions (0..1).
        float retransmit{};
        std::vector<NetLink> links;

        std::vector<Disk> disks;

        // What runs in the session, by name, from the user's cgroups.
        std::vector<RunningApp> apps;
        std::vector<RunningContainer> containers;
        // Every system service, failed first, then by name.
        std::vector<SystemService> services;

        // Each GPU's memory (dedicated VRAM, or an integrated GPU's carve-out),
        // the biggest first, at most MaxGpus; empty when none or unknown.
        std::vector<VideoMemory> gpus;
    };

    // Samples the system about once a second on a worker thread, while
    // running. `changed` gets each new snapshot on the main thread; the first
    // one comes after two samples, since rates need a previous sample.
    class SystemMonitor
    {
    public:
        ~SystemMonitor();

        void Start(std::function<void(const SystemSnapshot&)> changed);
        void SetRunning(bool running);
        const SystemSnapshot* Latest() const { return m_hasSnapshot ? &m_snapshot : nullptr; }

        struct Host;

    private:
        static gboolean OnTimer(gpointer data);
        void Sample();
        void Ingest(std::shared_ptr<SystemSample> sample);

        std::function<void(const SystemSnapshot&)> m_changed;
        guint m_timer{};
        bool m_running{};
        bool m_inFlight{};
        std::shared_ptr<SystemMonitor*> m_token{std::make_shared<SystemMonitor*>(this)};
        // Made on the first sample, so a monitor never started reads nothing.
        std::shared_ptr<Host> m_host;
        std::shared_ptr<SystemSample> m_previous;
        SystemSnapshot m_snapshot;
        bool m_hasSnapshot{};
    };
}
