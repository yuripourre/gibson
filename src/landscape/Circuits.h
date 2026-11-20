#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"
#include "Theme.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // A remote host and our connections to it.
    struct Remote
    {
        std::string address;
        int count{};
        int established{};
        bool incoming{};
        // Up to four ports, for the hover card.
        std::vector<int> ports;
        // Ids of the commands talking to it.
        std::vector<std::string> commands;
        // Distinct process names (comm), for the hover card.
        std::vector<std::string> processes;
        // Shown app name → how many sockets it holds here.
        std::map<std::string, int> appCounts;
        int commandCount{};
        int unattributed{};
    };

    // Where an app building stands and which icon it wears.
    struct AppWireOrigin
    {
        Vec3 place;
        std::string iconId;
        std::string iconFile;
        std::string iconFallback;
    };

    // Hosts by connection count, busiest first (ties in address order), at
    // most `max`. `owners` maps socket inodes to the command holding them.
    std::vector<Remote> AggregateRemotes(const std::vector<Socket>& sockets, const std::map<uint64_t, std::string>& owners, size_t max);

    // Where a host would like to stand: a stable cell of the grid behind the pad.
    Vec3 NodePosition(const District& district, const std::string& address);

    // Where the wires of `remotes` end: `peerAnchors` for other Gibson
    // computers, and for the rest their cell, or the next free one when
    // another host holds it. For RemoteNodePosition.
    std::map<std::string, Vec3> WireEnds(const District& district, const std::vector<Remote>& remotes, const std::map<std::string, Vec3>& peerAnchors);

    // Where a host's wires end: at its island when it is another Gibson
    // computer (`peerAnchors`, by address), else at its node.
    Vec3 RemoteNodePosition(const District& district, const std::string& address, const std::map<std::string, Vec3>& peerAnchors);

    // An orthogonal polyline on the floor, from origin to destination.
    struct WirePath
    {
        std::vector<Vec3> points;
    };

    // From an app building, through the gutter beside the app row.
    WirePath AppWirePath(const District& district, const std::string& address, Vec3 appPlace, Vec3 destination);

    // From the back of the obelisk, on a lane spread by `address`.
    WirePath ObeliskWirePath(const District& district, const std::string& address, Vec3 destination);

    // A trace from the obelisk to a node: out of its back to (cx, cz), then across.
    struct Route
    {
        float sx, sz, cx, cz;
    };
    Route RouteTo(const District& district, Vec3 node);

    // A bright blob running along a segment once.
    struct Pulse
    {
        float x0, z0, x1, z1;
        float start, duration;
        Vec3 color;
        float width;
    };
    void AddPulse(std::vector<Pulse>& pulses, float x0, float z0, float x1, float z1, float start, Vec3 color, float width);
    // Along a wire path, outward or inward.
    void AddWirePathPulse(std::vector<Pulse>& pulses, const WirePath& path, bool outward, float start, Vec3 color, float width = 0.16f);

    // Pulses for one sample's TCP events: new hosts first, then the rest of
    // the new connections on hosts picked at random, incoming ones inward, and
    // short red sparks for failures and resets. `known` are the hosts the
    // previous sample had.
    void SpawnConnectionPulses(std::vector<Pulse>& pulses, const District& district, const std::vector<Remote>& remotes,
        const std::set<std::string>& known, const SystemSnapshot& snapshot, float now, const Signals& signals, const Random& random,
        const std::map<std::string, Vec3>& peerAnchors = {}, const std::map<std::string, AppWireOrigin>& appOrigins = {},
        const std::map<std::string, WirePath>& peerPaths = {});

    // Hosts and the traces to them (dashed while still connecting), the first
    // six labelled, and the pulses in flight. Hosts that are other Gibson
    // computers (`peerAnchors`) get traces to their island and no node of
    // their own. A host with a path in `peerPaths` (the bus to its island) has
    // that one wire: no other trace is drawn to it, and its pulses run along it.
    void BuildCircuits(const District& district, const std::vector<Remote>& remotes, const std::vector<Pulse>& pulses, bool dark,
        LandGeometry& out, const std::map<std::string, Vec3>& peerAnchors = {},
        const std::map<std::string, AppWireOrigin>& appOrigins = {}, const std::map<std::string, WirePath>& peerPaths = {});
}
