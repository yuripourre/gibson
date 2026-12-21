#pragma once

// Other machines running Gibson, as plain data for the landscape.

#include "VideoMemory.h"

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
        // Its beacon is heard, but ssh cannot log in to it (no key, an unknown host key, a firewall, sshd off).
        CannotConnect,
    };

    // At most this many disks travel in the stats.
    constexpr size_t MaxPeerDisks = 6;

    // At most this many ports travel in the stats.
    constexpr size_t MaxPeerPorts = 24;

    // How a port is seen from outside: bits of PeerPort::flags.
    constexpr uint8_t PortListening = 1;
    constexpr uint8_t PortExposed = 2;
    // Not open, but the program that would open it is installed.
    constexpr uint8_t PortInstalled = 4;

    struct PeerPort
    {
        uint16_t port{};
        uint8_t flags{};

        bool operator==(const PeerPort&) const = default;
    };

    // Who listens on one of a computer's ports, as it tells (PORTNAMES), so
    // a port it took at random still shows what it is: the service its own
    // catalog took the listener for (by process or user), and the process.
    struct PeerPortName
    {
        uint16_t port{};
        std::string service;
        std::string process;

        bool operator==(const PeerPortName&) const = default;
    };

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
        // Its GPUs' memory, the biggest first (at most MaxGpus).
        std::vector<VideoMemory> gpus;
        std::vector<PeerDisk> disks;
        bool known{};
        // Sorted by port, at most MaxPeerPorts.
        std::vector<PeerPort> ports;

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

    // The worker name of the update a computer is installing (shown as a blue figure at work).
    inline constexpr const char* UpdateWorkerName = "update";
    // The worker that carries a file transfer, shown as a figure at work like a job.
    inline constexpr const char* TransferWorkerName = "send";
    // The key of the local job that shows an update on its way to a computer, followed by its fingerprint.
    inline constexpr const char* UpdateSendKeyPrefix = "update-send-";

    // A job waiting its turn, for the bricks beside a worker.
    struct PeerQueuedJob
    {
        std::string label;
        // Its detached-job id, so it can be taken off the line; empty when it cannot.
        std::string id;
        // It needs a GPU slot.
        bool gpu{};
        // Gibson's own job (the update, usually).
        bool core{};

        bool operator==(const PeerQueuedJob&) const = default;
    };

    // How many waiting jobs a computer tells about, oldest first.
    inline constexpr size_t MaxQueuedJobsTold = 24;

    // A generation job running on a computer (its GENJOB frames), for its door
    // and hover card.
    struct PeerGenJob
    {
        bool running{};
        std::string label;
        // 0..1 from the worker's PROGRESS lines; negative while it has said nothing.
        float progress{-1};
        // The latest PROGRESS line's message.
        std::string message;
        // Seconds it had been running when this was sent (or, in a PeerView, by now).
        double elapsed{};
        // The worker that has it (gen-dispatch's `WORKER <name>` line); empty when unknown.
        std::string worker;
        // The last log lines, oldest first: only for this computer's own job.
        std::vector<std::string> lines;
        // This computer's own job's key (a detached job's id, or attached-N),
        // so its figure stops that one; never sent to other computers.
        std::string key;
        // Detached jobs waiting their turn behind it.
        int queued{};
        // How many jobs that computer runs at once (gen-jobs); 0: it does not
        // say (an older Gibson: one at a time). Like `queued`, the computer's,
        // kept on its first job.
        int limit{};
        // It holds one of that computer's GPU slots (it needs gpu).
        bool gpu{};
        // How many GPU jobs that computer runs at once ([gen-resources] gpu); 0:
        // none set, or an older Gibson. Like `limit`, kept on its first job.
        int gpuSlots{};
        // A detached job's id; empty for an attached one, or when it was not said.
        std::string id;
        // Jobs waiting, oldest first. Empty when only `queued` was said (an older Gibson).
        std::vector<PeerQueuedJob> line;
        bool operator==(const PeerGenJob&) const = default;
    };

    // One of a computer's generation workers (gen-dispatch's `workers`), for its figure.
    struct PeerWorker
    {
        std::string name;
        bool ready{true};
        // Why it is not ready.
        std::string reason;
        // What it can make, comma-separated ("run", "image,video").
        std::string kinds;
        bool operator==(const PeerWorker&) const = default;
    };

    // One of a computer's network interfaces, as it tells (NETLINKS).
    struct PeerLink
    {
        std::string name;
        // IPv4, as text; empty when it has none (a VPN, or down).
        std::string address;
        // 'w' Wi-Fi, 'e' wired, 'v' a VPN.
        char kind{'e'};
        bool up{};
        bool operator==(const PeerLink&) const = default;
    };
    inline constexpr size_t MaxPeerLinks = 8;

    struct PeerView
    {
        std::string fingerprint;
        std::string name;
        // Where it was last heard from (IPv4), empty before that, and the port its ssh listens on.
        std::string address;
        uint16_t port{};
        // The account Gibson runs as there, which ssh logs in as (empty: not known).
        std::string user;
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
        // The generation job running on it, if any: the one that has run
        // longest when it runs several, with the line and limit of the computer.
        PeerGenJob gen;
        // The jobs it runs beside that one, oldest first (running, each).
        std::vector<PeerGenJob> otherGen;
        // Its generation workers, in their order (empty: none, or an older Gibson).
        std::vector<PeerWorker> workers;
        // Who listens on its ports, by port (empty: none named, or an older Gibson).
        std::vector<PeerPortName> portNames;
        // The port it serves browser terminals on, for http://<address>:<webPort> (0: none, or an older Gibson).
        uint16_t webPort{};
        // The model it chose for its CPU prism: the key (SHA-256) of its mesh,
        // fetched with PRISMMESH (empty: a plain prism, or an older Gibson).
        std::string prismModel;
        // Its CPU package temperature, °C, in 5° steps, as it last told (CPUTEMP);
        // 0 when not known (no sensor there, or an older Gibson).
        int celsius{};
        // The language models it serves for the others (LLMMODELS); empty: none, or an older Gibson.
        std::vector<std::string> llmModels;
        // Its network interfaces, as it last told (NETLINKS); empty for an older Gibson.
        std::vector<PeerLink> links;
        // The gibson.conf hosts= entry it was added by, when it is reached by
        // address instead of by beacon (a rented server); empty otherwise.
        std::string host;
        // It will open a picture or a video fullscreen (SHOW). False for an older
        // Gibson, or one with no display, or with remote commands off.
        bool show{};
        // The files moving to or from it now, as a job: running while `progress` is 0..1, with the
        // file's name for its label (never one of its `gen` jobs, so it takes no job slot).
        PeerGenJob transfer;
        // This computer is sending it a new Gibson right now.
        bool updateSending{};
        // Where its island stands (false: the default place in the row).
        bool hasIsland{};
        float islandX{};
        float islandZ{};
        // Its island is locked in place: it cannot be dragged.
        bool locked{};
    };

    // A new Gibson is on its way to that computer, or it is building one (its own update job runs).
    inline bool PeerUpdating(const PeerView& peer)
    {
        if (peer.updateSending)
        {
            return true;
        }
        if (peer.gen.running && peer.gen.worker == UpdateWorkerName)
        {
            return true;
        }
        for (const PeerGenJob& other : peer.otherGen)
        {
            if (other.running && other.worker == UpdateWorkerName)
            {
                return true;
            }
        }
        return false;
    }

    // Every generation job running on it, the one that has run longest first.
    inline std::vector<const PeerGenJob*> RunningGenJobs(const PeerView& peer)
    {
        std::vector<const PeerGenJob*> jobs;
        if (peer.gen.running)
        {
            jobs.push_back(&peer.gen);
            for (const PeerGenJob& other : peer.otherGen)
            {
                jobs.push_back(&other);
            }
        }
        return jobs;
    }

    // Whether the door is lit and can be entered.
    inline bool Reachable(const PeerView& peer)
    {
        return peer.self || peer.state == PeerState::Online;
    }

    // Its state in words.
    inline std::string PeerStateText(const PeerView& peer)
    {
        if (peer.self)
        {
            return "This computer";
        }
        switch (peer.state)
        {
        case PeerState::Unpaired:
            return "Not paired";
        case PeerState::Looking:
            return "Connecting";
        case PeerState::Online:
            return "Online";
        case PeerState::Asleep:
            return "Asleep";
        case PeerState::Off:
            return "(turned off)";
        case PeerState::Unreachable:
            return "(not reachable)";
        case PeerState::CannotConnect:
            return "(heard, but ssh cannot log in)";
        }
        return {};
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
    // How a computer's worker figure is known: gibson-worker://<fingerprint>/<worker>.
    constexpr const char* WorkerScheme = "gibson-worker://";
    // A detached job, so it can be stopped or taken off the line: gibson-job://<fingerprint>/<id>.
    constexpr const char* JobScheme = "gibson-job://";
    // The screen on a computer that will show a picture or a video: gibson-show://<fingerprint>.
    constexpr const char* ShowScheme = "gibson-show://";
}
