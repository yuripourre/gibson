#pragma once

#include <glib.h>

#include <cstdint>
#include <functional>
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
    };

    struct Disk
    {
        std::string path;
        double total{};
        double used{};
        // Bytes per second read plus written on its device.
        double ioRate{};
    };

    struct SystemSample;

    // One second of the machine, from /proc only.
    struct SystemSnapshot
    {
        double memTotal{};
        double memUsed{};
        double swapTotal{};
        double swapUsed{};
        // Share of the last 10 s some task stalled waiting on memory (0..100).
        double memPressure{};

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
        // Ports something listens on.
        std::vector<int> listening;

        std::vector<Disk> disks;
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

    private:
        static gboolean OnTimer(gpointer data);
        void Sample();
        void Ingest(std::shared_ptr<SystemSample> sample);

        std::function<void(const SystemSnapshot&)> m_changed;
        guint m_timer{};
        bool m_running{};
        bool m_inFlight{};
        std::shared_ptr<SystemMonitor*> m_token{std::make_shared<SystemMonitor*>(this)};
        std::shared_ptr<SystemSample> m_previous;
        SystemSnapshot m_snapshot;
        bool m_hasSnapshot{};
    };
}
