#pragma once

// Computers added by address (gibson.conf hosts=), for the ones beacons cannot
// reach: a rented server on the internet, another network. Every so often each
// one is asked who it is (HELLO, over ssh), and the answer is handed on as if
// its beacon had been heard: a door appears, and once paired it is dialed like
// any other. Only what ssh lets in answers; every later connection is pinned to
// the id it gave.

#include "ChannelTracker.h"
#include "Identity.h"
#include "WorkerPool.h"

#include <glib.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // As often as beacons go out, so an added computer stays on the row the same way.
    constexpr unsigned HostProbeSeconds = 30;
    constexpr size_t MaxProbedHosts = 32;

    struct HostAddress
    {
        std::string host;
        uint16_t port{};
        // The account to log in as; empty: whichever ssh would use.
        std::string user;

        bool operator==(const HostAddress&) const = default;
    };

    // "203.0.113.7", "vps.example.com:2222", "[::1]" is not IPv4 and so not one;
    // "ana@vps.example.com:2222" logs in as ana; the port is ssh's (22) when not given.
    // Nullopt for anything else.
    std::optional<HostAddress> ParseHostAddress(std::string_view text);

    struct HostHeard
    {
        // The hosts= entry it was asked as.
        std::string entry;
        std::string fingerprint;
        std::string name;
        // Where it answered from (host order), and the port it was asked on.
        uint32_t address{};
        uint16_t port{};
        std::string user;
    };

    class HostProbe
    {
    public:
        // The hosts= entries, read again for every round (main thread).
        using Hosts = std::function<std::vector<std::string>()>;
        // Main thread: one host answered.
        using Heard = std::function<void(const HostHeard&)>;

        HostProbe(WorkerPool& pool, ChannelTracker& tracker, const Identity& identity)
            : m_pool{pool}
            , m_tracker{tracker}
            , m_identity{identity}
        {
        }
        ~HostProbe() { Stop(); }
        HostProbe(const HostProbe&) = delete;
        HostProbe& operator=(const HostProbe&) = delete;

        void Start(Hosts hosts, Heard heard);
        void Stop();
        // A round now (a host was just added), unless one is on its way.
        void ProbeNow();

        // The hosts= entry a computer was last heard as; empty when it was not added by address.
        std::string EntryOf(const std::string& fingerprint) const;

    private:
        void Round();

        WorkerPool& m_pool;
        ChannelTracker& m_tracker;
        const Identity& m_identity;
        Hosts m_hosts;
        Heard m_heard;
        guint m_timer{};
        bool m_busy{};
        // Main thread: entry -> the fingerprint that last answered there.
        std::map<std::string, std::string> m_answered;
    };
}
