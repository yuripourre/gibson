#include "Circuits.h"

#include "Apps.h"
#include "CgroupParsers.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace Gibson
{
    namespace
    {
        constexpr float PulseSpeed = 7;
        constexpr int MaxPulsesPerSample = 10;
        constexpr int MaxSparks = 6;
        constexpr int LabelledHosts = 6;
        constexpr int MaxProcessNames = 8;
        constexpr float StationIconSize = 0.28f;
        constexpr float ObeliskBackOffset = 0.9f;
        constexpr float ObeliskLaneHalfWidth = 3.2f;
        constexpr float WireLanePitch = 0.18f;
        constexpr float TraceWidth = 0.045f;
        constexpr uint32_t HostColumns = 14;
        constexpr float HostColumnStep = 1.4f;
        constexpr uint32_t HostRows = 4;
        constexpr float HostFirstRow = 3.5f;
        constexpr float HostRowStep = 1.15f;

        // Rows from the pad's back edge toward the river, clear of the peers' islands.
        Vec3 HostCellPlace(const District& district, uint32_t cell)
        {
            const float column = static_cast<float>(cell % HostColumns) - static_cast<float>(HostColumns - 1) / 2;
            return {district.ox + column * HostColumnStep, 0, district.oz - HostFirstRow - static_cast<float>(cell / HostColumns) * HostRowStep};
        }

        float ObeliskLaneX(const District& district, const std::string& address)
        {
            const float lane = Unit(Hash(address));
            return district.ox + (lane * 2.0f - 1.0f) * ObeliskLaneHalfWidth;
        }

        float GutterX(const District& district, const std::string& address)
        {
            return AppWireGutterX(district) + Unit(Hash(address, 11)) * WireLanePitch;
        }

        void EmitWirePath(LandGeometry& out, const WirePath& path, FlowKind kind, Vec3 color, float alpha)
        {
            AddPolyline(out, path.points, TraceWidth, kind, color, alpha);
        }

        std::optional<Vec3> SingleAppOrigin(const Remote& remote, const std::map<std::string, AppWireOrigin>& appOrigins)
        {
            if (remote.appCounts.size() != 1 || remote.commandCount != 0 || remote.unattributed != 0)
            {
                return std::nullopt;
            }
            const auto origin = appOrigins.find(remote.appCounts.begin()->first);
            if (origin == appOrigins.end())
            {
                return std::nullopt;
            }
            return origin->second.place;
        }

        WirePath HostWirePath(const District& district, const Remote& remote, Vec3 destination, const std::optional<Vec3>& appOrigin,
            const std::map<std::string, WirePath>& peerPaths)
        {
            // Another Gibson computer has its bus, and traffic runs along that.
            if (const auto bus = peerPaths.find(remote.address); bus != peerPaths.end())
            {
                return bus->second;
            }
            if (appOrigin)
            {
                return AppWirePath(district, remote.address, *appOrigin, destination);
            }
            return ObeliskWirePath(district, remote.address, destination);
        }

        // The wire of one of the host's flows going the way the pulse goes (any, when none does), when it has one.
        const WirePath* FlowPulsePath(const Remote& remote, bool outward, const std::map<std::string, WirePath>& flowPaths, const Random& random)
        {
            std::vector<const WirePath*> same, other;
            for (const RemoteFlow& flow : remote.flows)
            {
                const auto path = flowPaths.find(FlowKey(remote.address, flow));
                if (path != flowPaths.end())
                {
                    (flow.outgoing == outward ? same : other).push_back(&path->second);
                }
            }
            const std::vector<const WirePath*>& from = same.empty() ? other : same;
            if (from.empty())
            {
                return nullptr;
            }
            return from[std::min(static_cast<size_t>(random() * static_cast<double>(from.size())), from.size() - 1)];
        }

        int Pick(const Random& random, size_t count)
        {
            return std::min(static_cast<int>(random() * static_cast<double>(count)), static_cast<int>(count) - 1);
        }
    }

    std::vector<Remote> AggregateRemotes(const std::vector<Socket>& sockets, const std::map<uint64_t, std::string>& owners, size_t max)
    {
        std::map<std::string, Remote> byAddress;
        for (const Socket& socket : sockets)
        {
            Remote& remote = byAddress[socket.remote];
            remote.address = socket.remote;
            ++remote.count;
            remote.established += socket.established ? 1 : 0;
            remote.incoming = remote.incoming || !socket.outgoing;
            // Their port for connections out, ours for connections in.
            const int port = socket.outgoing ? socket.remotePort : socket.localPort;
            auto flow = std::find_if(remote.flows.begin(), remote.flows.end(), [&](const RemoteFlow& f) { return f.port == port && f.outgoing == socket.outgoing; });
            if (flow == remote.flows.end() && remote.flows.size() < MaxRemoteFlows)
            {
                remote.flows.push_back({port, socket.outgoing, 0, 0});
                flow = remote.flows.end() - 1;
            }
            if (flow != remote.flows.end())
            {
                ++flow->count;
                flow->established += socket.established ? 1 : 0;
            }
            if (std::find(remote.ports.begin(), remote.ports.end(), port) == remote.ports.end() && remote.ports.size() < 4)
            {
                remote.ports.push_back(port);
            }
            if (auto owner = owners.find(socket.inode); owner != owners.end() &&
                std::find(remote.commands.begin(), remote.commands.end(), owner->second) == remote.commands.end())
            {
                remote.commands.push_back(owner->second);
            }
            if (owners.count(socket.inode))
            {
                ++remote.commandCount;
                continue;
            }
            if (!socket.app.empty())
            {
                ++remote.appCounts[AppName(socket.app)];
            }
            else
            {
                ++remote.unattributed;
            }
            if (!socket.process.empty() &&
                std::find(remote.processes.begin(), remote.processes.end(), socket.process) == remote.processes.end() &&
                remote.processes.size() < MaxProcessNames)
            {
                remote.processes.push_back(socket.process);
            }
        }
        std::vector<Remote> remotes;
        for (auto& [address, remote] : byAddress)
        {
            remotes.push_back(std::move(remote));
        }
        std::stable_sort(remotes.begin(), remotes.end(), [](const Remote& a, const Remote& b) { return a.count > b.count; });
        if (remotes.size() > max)
        {
            remotes.resize(max);
        }
        return remotes;
    }

    Vec3 NodePosition(const District& district, const std::string& address)
    {
        return HostCellPlace(district, Hash(address) % HostColumns + (Hash(address, 7) % HostRows) * HostColumns);
    }

    std::map<std::string, Vec3> WireEnds(const District& district, const std::vector<Remote>& remotes, const std::map<std::string, Vec3>& peerAnchors)
    {
        std::map<std::string, Vec3> ends = peerAnchors;
        std::vector<std::string> addresses;
        for (const Remote& remote : remotes)
        {
            if (!peerAnchors.count(remote.address))
            {
                addresses.push_back(remote.address);
            }
        }
        // In a fixed order, so hosts settle the same way whatever order they came in.
        std::sort(addresses.begin(), addresses.end());
        std::set<uint32_t> taken;
        for (const std::string& address : addresses)
        {
            uint32_t cell = Hash(address) % HostColumns + (Hash(address, 7) % HostRows) * HostColumns;
            for (uint32_t tries = 0; tries < HostColumns * HostRows && taken.count(cell); ++tries)
            {
                cell = (cell + 1) % (HostColumns * HostRows);
            }
            taken.insert(cell);
            ends[address] = HostCellPlace(district, cell);
        }
        return ends;
    }

    Vec3 RemoteNodePosition(const District& district, const std::string& address, const std::map<std::string, Vec3>& peerAnchors)
    {
        const auto anchor = peerAnchors.find(address);
        return anchor != peerAnchors.end() ? anchor->second : NodePosition(district, address);
    }

    WirePath AppWirePath(const District& district, const std::string& address, Vec3 appPlace, Vec3 destination)
    {
        const float gutter = GutterX(district, address);
        return {{appPlace, {gutter, 0, appPlace.z}, {gutter, 0, destination.z}, destination}};
    }

    WirePath ObeliskWirePath(const District& district, const std::string& address, Vec3 destination)
    {
        const float sx = ObeliskLaneX(district, address);
        const float back = district.oz - ObeliskBackOffset;
        return {{{sx, 0, back}, {sx, 0, destination.z}, destination}};
    }

    std::string FlowKey(const std::string& address, const RemoteFlow& flow)
    {
        return address + (flow.outgoing ? ">" : "<") + std::to_string(flow.port);
    }

    std::map<std::string, WirePath> FlowPaths(const District& district, const std::vector<Remote>& remotes,
        const std::map<std::string, PeerPlates>& peers, const std::map<int, Vec3>& localPlates)
    {
        // Wires of one computer turn on rows a step apart, and those of connections they opened a step past ours.
        constexpr float TurnStep = 0.12f;
        constexpr float InwardClearance = 0.3f;
        std::map<std::string, WirePath> paths;
        const Vec3 station = LocalStationCenter(district);
        const float back = station.z - LocalScale().padDepth / 2;
        const float front = station.z + LocalScale().padDepth / 2;
        for (const Remote& remote : remotes)
        {
            const auto found = peers.find(remote.address);
            if (found == peers.end())
            {
                continue;
            }
            const PeerPlates& peer = found->second;
            float step = 0;
            for (const RemoteFlow& flow : remote.flows)
            {
                Vec3 end = peer.plug;
                if (flow.outgoing)
                {
                    // Their port: its plate when it has one.
                    const auto plate = std::find_if(peer.plates.begin(), peer.plates.end(), [&](const auto& p) { return p.first == flow.port; });
                    end = plate != peer.plates.end() ? plate->second : peer.plug;
                    const float turn = peer.turn + step;
                    paths[FlowKey(remote.address, flow)] = {{{peer.startX, 0, back}, {peer.startX, 0, turn}, {end.x, 0, turn}, {end.x, 0, end.z}}};
                }
                else
                {
                    // Ours: our plate for it, else the front of our pad. The path runs from our side, as the others do.
                    const auto mine = localPlates.find(flow.port);
                    const Vec3 start = mine != localPlates.end() ? mine->second : Vec3{station.x, 0, front};
                    const float turn = std::max({peer.turn, start.z, end.z}) + InwardClearance + step;
                    paths[FlowKey(remote.address, flow)] = {{{start.x, 0, start.z}, {start.x, 0, turn}, {end.x, 0, turn}, {end.x, 0, end.z}}};
                }
                step += TurnStep;
            }
        }
        return paths;
    }

    Route RouteTo(const District& district, Vec3 node)
    {
        const WirePath path = ObeliskWirePath(district, std::to_string(node.x) + "," + std::to_string(node.z), node);
        return {path.points[0].x, path.points[0].z, path.points[1].x, path.points[1].z};
    }

    void AddPulse(std::vector<Pulse>& pulses, float x0, float z0, float x1, float z1, float start, Vec3 color, float width)
    {
        const float duration = std::max(0.12f, std::hypot(x1 - x0, z1 - z0) / PulseSpeed);
        pulses.push_back({x0, z0, x1, z1, start, duration, color, width});
    }

    void AddWirePathPulse(std::vector<Pulse>& pulses, const WirePath& path, bool outward, float start, Vec3 color, float width)
    {
        if (path.points.size() < 2)
        {
            return;
        }
        float at = start;
        if (outward)
        {
            for (size_t i = 1; i < path.points.size(); ++i)
            {
                const Vec3& a = path.points[i - 1];
                const Vec3& b = path.points[i];
                const float duration = std::max(0.12f, std::hypot(b.x - a.x, b.z - a.z) / PulseSpeed);
                AddPulse(pulses, a.x, a.z, b.x, b.z, at, color, width);
                at += duration;
            }
        }
        else
        {
            for (size_t i = path.points.size(); i > 1; --i)
            {
                const Vec3& a = path.points[i - 1];
                const Vec3& b = path.points[i - 2];
                const float duration = std::max(0.12f, std::hypot(b.x - a.x, b.z - a.z) / PulseSpeed);
                AddPulse(pulses, a.x, a.z, b.x, b.z, at, color, width);
                at += duration;
            }
        }
    }

    void SpawnConnectionPulses(std::vector<Pulse>& pulses, const District& district, const std::vector<Remote>& remotes,
        const std::set<std::string>& known, const SystemSnapshot& snapshot, float now, const Signals& signals, const Random& random,
        const std::map<std::string, Vec3>& peerAnchors, const std::map<std::string, AppWireOrigin>& appOrigins,
        const std::map<std::string, WirePath>& peerPaths, const std::map<std::string, WirePath>& flowPaths)
    {
        const std::map<std::string, Vec3> ends = WireEnds(district, remotes, peerAnchors);
        const auto pathFor = [&](const Remote& remote, const Vec3& node, bool outward) {
            if (const WirePath* flow = FlowPulsePath(remote, outward, flowPaths, random))
            {
                return *flow;
            }
            return HostWirePath(district, remote, node, SingleAppOrigin(remote, appOrigins), peerPaths);
        };
        int budget = MaxPulsesPerSample;
        float start = now;
        int outward = snapshot.activeOpens;
        const Vec3 outColor = Lighten(signals.trace, 0.35f);
        for (const Remote& remote : remotes)
        {
            if (budget > 0 && !known.count(remote.address) && !remote.incoming)
            {
                const Vec3 node = RemoteNodePosition(district, remote.address, ends);
                const WirePath path = pathFor(remote, node, true);
                AddWirePathPulse(pulses, path, true, start, outColor);
                start += 0.12f;
                --budget;
                --outward;
            }
        }
        if (!remotes.empty())
        {
            for (; outward > 0 && budget > 0; --outward, --budget)
            {
                const Remote& remote = remotes[Pick(random, remotes.size())];
                const Vec3 node = RemoteNodePosition(district, remote.address, ends);
                const WirePath path = pathFor(remote, node, true);
                AddWirePathPulse(pulses, path, true, start, outColor);
                start += 0.12f;
            }
            std::vector<const Remote*> incoming;
            for (const Remote& remote : remotes)
            {
                if (remote.incoming)
                {
                    incoming.push_back(&remote);
                }
            }
            for (int i = 0; i < snapshot.passiveOpens && budget > 0; ++i, --budget)
            {
                const Remote& remote = incoming.empty() ? remotes[Pick(random, remotes.size())] : *incoming[Pick(random, incoming.size())];
                const Vec3 node = RemoteNodePosition(district, remote.address, ends);
                const WirePath path = pathFor(remote, node, false);
                AddWirePathPulse(pulses, path, false, start, signals.up);
                start += 0.12f;
            }
        }
        // Failed attempts and resets: short red sparks off the core.
        for (int i = 0; i < std::min(MaxSparks, snapshot.attemptFails + snapshot.resets); ++i)
        {
            const float angle = Pi * (1.05f + 0.9f * static_cast<float>(random()));
            AddPulse(pulses, district.ox + std::cos(angle) * 1.8f, district.oz + std::sin(angle) * 1.8f, district.ox + std::cos(angle) * 3.4f,
                district.oz + std::sin(angle) * 3.4f, now + static_cast<float>(i) * 0.15f, signals.hot, 0.2f);
        }
    }

    void BuildCircuits(const District& district, const std::vector<Remote>& remotes, const std::vector<Pulse>& pulses, bool dark,
        LandGeometry& out, const std::map<std::string, Vec3>& peerAnchors, const std::map<std::string, AppWireOrigin>& appOrigins,
        const std::map<std::string, WirePath>& peerPaths, const std::map<std::string, WirePath>& flowPaths)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const std::map<std::string, Vec3> ends = WireEnds(district, remotes, peerAnchors);
        int labelled = 0;
        for (const Remote& remote : remotes)
        {
            const bool atPeer = peerAnchors.count(remote.address) > 0;
            const Vec3 node = RemoteNodePosition(district, remote.address, ends);
            const bool pending = remote.established == 0;
            const Vec3 color = pending ? MarkerColor(dark) : remote.incoming ? signals.up : signals.trace;
            const float alpha = std::min(0.95f, 0.45f + 0.08f * static_cast<float>(remote.count));
            const FlowKind kind = pending ? FlowKind::Dashes : FlowKind::Trace;

            const bool commandOnly = remote.commandCount == remote.count;
            bool needObelisk = remote.unattributed > 0;
            for (const auto& [app, count] : remote.appCounts)
            {
                (void)count;
                if (!appOrigins.count(app))
                {
                    needObelisk = true;
                }
            }
            // Another Gibson computer: one wire per port in use, from here to its plate there.
            for (const RemoteFlow& flow : remote.flows)
            {
                const auto path = flowPaths.find(FlowKey(remote.address, flow));
                if (path != flowPaths.end())
                {
                    const FlowKind flowKind = flow.established == 0 ? FlowKind::Dashes : FlowKind::Trace;
                    const float flowAlpha = std::min(0.95f, 0.55f + 0.08f * static_cast<float>(flow.count));
                    EmitWirePath(out, path->second, flowKind, flow.outgoing ? signals.trace : signals.up, flowAlpha);
                }
            }
            // A peer's idle wire is its bus, drawn by the island's part.
            if (!commandOnly && !peerPaths.count(remote.address))
            {
                for (const auto& [app, count] : remote.appCounts)
                {
                    (void)count;
                    const auto origin = appOrigins.find(app);
                    if (origin != appOrigins.end())
                    {
                        EmitWirePath(out, AppWirePath(district, remote.address, origin->second.place, node), kind, color, alpha);
                    }
                }
                if (needObelisk || remote.appCounts.empty())
                {
                    EmitWirePath(out, ObeliskWirePath(district, remote.address, node), kind, color, alpha);
                }
            }
            if (atPeer)
            {
                continue;
            }
            const float size = 0.3f + 0.05f * static_cast<float>(std::min(remote.count, 8));
            const float height = 0.16f + 0.05f * static_cast<float>(std::min(remote.count, 8));
            out.blocks.push_back(Block(node.x, 0, node.z, size, height, size, Lighten(color, 0.1f)));

            std::string ports;
            for (int port : remote.ports)
            {
                ports += (ports.empty() ? "port " : ", ") + std::to_string(port);
            }
            std::string detail = std::to_string(remote.count) + (remote.count == 1 ? " connection" : " connections") +
                (pending ? ", still connecting" : remote.established < remote.count ? ", some connecting" : "") +
                (remote.incoming ? " (incoming)" : "") + " · " + ports;
            if (!remote.processes.empty())
            {
                detail += "\n";
                for (size_t i = 0; i < remote.processes.size(); ++i)
                {
                    if (i > 0)
                    {
                        detail += ", ";
                    }
                    detail += remote.processes[i];
                }
            }
            out.boxes.push_back({{node.x - size / 2, 0, node.z - size / 2}, {node.x + size / 2, height, node.z + size / 2},
                {remote.address, detail, {node.x, height, node.z}}});
            if (remote.appCounts.size() == 1 && remote.commandCount == 0 && remote.unattributed == 0)
            {
                const auto origin = appOrigins.find(remote.appCounts.begin()->first);
                if (origin != appOrigins.end() && !origin->second.iconId.empty())
                {
                    out.icons.push_back({origin->second.iconId, node.x, height + StationIconSize / 2, node.z, StationIconSize, origin->second.iconFile,
                        origin->second.iconFallback});
                }
            }
            if (labelled < LabelledHosts)
            {
                out.labels.push_back({remote.address, node.x, node.z + size / 2 + 0.25f, 0.2f, palette.subtext, 0.85f});
                ++labelled;
            }
        }

        for (const Pulse& pulse : pulses)
        {
            out.flows.push_back(Flow(pulse.x0, pulse.z0, pulse.x1, pulse.z1, pulse.width, FlowKind::Pulse, pulse.duration, pulse.start, pulse.color, 1));
        }
    }
}
