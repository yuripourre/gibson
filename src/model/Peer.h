#pragma once

// Other machines running Gibson, as plain data for the landscape.

#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    enum class PeerState
    {
        // Heard on the network, never paired.
        Unpaired,
        // Paired and expected: a first look is in progress.
        Looking,
        Online,
        // Said goodbye before suspending.
        Asleep,
        // Said goodbye on quitting or shutting down.
        Off,
        // Went silent without saying goodbye.
        Unreachable,
        // Its beacon is heard, but it cannot be connected to.
        Firewalled,
    };

    // At most this many disks travel in the stats.
    constexpr size_t MaxPeerDisks = 6;

    struct PeerDisk
    {
        std::string name;
        double used{};
        double total{};
    };

    // What a peer reports about itself, in the steps it is sent in.
    struct PeerStats
    {
        // 0..100.
        int cpuPercent{};
        int cores{};
        double memUsed{};
        double memTotal{};
        double vramUsed{};
        double vramTotal{};
        std::string vramName;
        std::vector<PeerDisk> disks;
        bool known{};
        bool ollamaKnown{};
        bool ollamaInstalled{};
        bool ollamaRunning{};

        bool operator==(const PeerStats&) const = default;
    };

    inline bool operator==(const PeerDisk& a, const PeerDisk& b)
    {
        return a.name == b.name && a.used == b.used && a.total == b.total;
    }

    // A command its owner shows to the computers paired with it.
    struct PeerCommand
    {
        std::string id;
        std::string name;
        std::string command;
        std::string cwd;

        bool operator==(const PeerCommand&) const = default;
    };

    // At most this many are shared, each at most this long, so a listing stays small.
    constexpr size_t MaxSharedCommands = 12;
    constexpr size_t MaxSharedCommandBytes = 4096;

    struct PeerView
    {
        std::string fingerprint;
        std::string name;
        // Where it was last heard from (IPv4), empty before that.
        std::string address;
        PeerState state{PeerState::Unpaired};
        bool self{};
        bool paired{};
        // Seconds since the epoch; 0 when never.
        double lastSeen{};
        PeerStats stats;
        // 0..1 while files are moving to or from it, otherwise negative.
        float progress{-1};
        // The file moving now.
        std::string progressNote;
        // Across everything queued for it: files sent of all, other drops
        // waiting, and what the next of them are called.
        int filesDone{};
        int filesTotal{};
        int queued{};
        std::vector<std::string> waiting;
        // What it shares to run on it; see PeerCommand.
        std::vector<PeerCommand> commands;
    };

    // Whether the door is lit and can be entered.
    inline bool Reachable(const PeerView& peer)
    {
        return peer.self || peer.state == PeerState::Online;
    }

    // Where what other machines send goes, under the share: never listed or
    // served; and the attribute every received file carries (who sent it).
    constexpr const char* ReceivedFolder = "Received";
    constexpr const char* FromAttribute = "user.gibson.from";
    // Under the cache folder: files fetched from other machines to be opened.
    constexpr const char* FetchedFolder = "gibson/share";

    // The uri that opens a peer's share, and the path part of one.
    constexpr const char* ShareScheme = "gibson://";
    // How a shared command of a peer is known: gibson-run://<fingerprint>/<id>.
    constexpr const char* RunScheme = "gibson-run://";
}
