#include "Circuits.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float PulseSpeed = 7;
        constexpr int MaxPulsesPerSample = 10;
        constexpr int MaxSparks = 6;
        constexpr int LabelledHosts = 6;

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
            if (std::find(remote.ports.begin(), remote.ports.end(), port) == remote.ports.end() && remote.ports.size() < 4)
            {
                remote.ports.push_back(port);
            }
            if (auto owner = owners.find(socket.inode); owner != owners.end() &&
                std::find(remote.commands.begin(), remote.commands.end(), owner->second) == remote.commands.end())
            {
                remote.commands.push_back(owner->second);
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
        // The back half-circle, so traces fan away from the world.
        const float angle = Pi * (1.08f + 0.84f * Unit(Hash(address)));
        const float radius = 3.6f + 2.8f * Unit(Hash(address, 7));
        return {district.ox + std::cos(angle) * radius, 0, district.oz + std::sin(angle) * radius};
    }

    Vec3 RemoteNodePosition(const District& district, const std::string& address, const std::map<std::string, Vec3>& peerAnchors)
    {
        const auto anchor = peerAnchors.find(address);
        return anchor != peerAnchors.end() ? anchor->second : NodePosition(district, address);
    }

    Route RouteTo(const District& district, Vec3 node)
    {
        const float side = std::clamp((node.x - district.ox) / 6.4f, -1.0f, 1.0f);
        const float sx = district.ox + side * 0.8f;
        return {sx, district.oz - 0.9f, sx, node.z};
    }

    void AddPulse(std::vector<Pulse>& pulses, float x0, float z0, float x1, float z1, float start, Vec3 color, float width)
    {
        const float duration = std::max(0.12f, std::hypot(x1 - x0, z1 - z0) / PulseSpeed);
        pulses.push_back({x0, z0, x1, z1, start, duration, color, width});
    }

    void AddRoutePulse(std::vector<Pulse>& pulses, const District& district, Vec3 node, bool outward, float start, Vec3 color)
    {
        const Route r = RouteTo(district, node);
        const float first = std::max(0.12f, std::fabs(r.cz - r.sz) / PulseSpeed);
        const float second = std::max(0.12f, std::fabs(node.x - r.cx) / PulseSpeed);
        if (outward)
        {
            AddPulse(pulses, r.sx, r.sz, r.cx, r.cz, start, color, 0.16f);
            AddPulse(pulses, r.cx, r.cz, node.x, node.z, start + first, color, 0.16f);
        }
        else
        {
            AddPulse(pulses, node.x, node.z, r.cx, r.cz, start, color, 0.16f);
            AddPulse(pulses, r.cx, r.cz, r.sx, r.sz, start + second, color, 0.16f);
        }
    }

    void SpawnConnectionPulses(std::vector<Pulse>& pulses, const District& district, const std::vector<Remote>& remotes,
        const std::set<std::string>& known, const SystemSnapshot& snapshot, float now, const Signals& signals, const Random& random,
        const std::map<std::string, Vec3>& peerAnchors)
    {
        int budget = MaxPulsesPerSample;
        float start = now;
        int outward = snapshot.activeOpens;
        const Vec3 outColor = Lighten(signals.trace, 0.35f);
        for (const Remote& remote : remotes)
        {
            if (budget > 0 && !known.count(remote.address) && !remote.incoming)
            {
                AddRoutePulse(pulses, district, RemoteNodePosition(district, remote.address, peerAnchors), true, start, outColor);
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
                AddRoutePulse(pulses, district, RemoteNodePosition(district, remote.address, peerAnchors), true, start, outColor);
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
                AddRoutePulse(pulses, district, RemoteNodePosition(district, remote.address, peerAnchors), false, start, signals.up);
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
        LandGeometry& out, const std::map<std::string, Vec3>& peerAnchors)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        int labelled = 0;
        for (const Remote& remote : remotes)
        {
            const bool atPeer = peerAnchors.count(remote.address) > 0;
            const Vec3 node = RemoteNodePosition(district, remote.address, peerAnchors);
            const Route r = RouteTo(district, node);
            const bool pending = remote.established == 0;
            const Vec3 color = pending ? MarkerColor(dark) : remote.incoming ? signals.up : signals.trace;
            const float alpha = std::min(0.95f, 0.45f + 0.08f * static_cast<float>(remote.count));
            const FlowKind kind = pending ? FlowKind::Dashes : FlowKind::Trace;
            out.flows.push_back(Flow(r.sx, r.sz, r.cx, r.cz, 0.07f, kind, 0, 0, color, alpha));
            out.flows.push_back(Flow(r.cx, r.cz, node.x, node.z, 0.07f, kind, 0, 0, color, alpha));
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
            const std::string detail = std::to_string(remote.count) + (remote.count == 1 ? " connection" : " connections") +
                (pending ? ", still connecting" : remote.established < remote.count ? ", some connecting" : "") +
                (remote.incoming ? " (incoming)" : "") + " · " + ports;
            out.boxes.push_back({{node.x - size / 2, 0, node.z - size / 2}, {node.x + size / 2, height, node.z + size / 2},
                {remote.address, detail, {node.x, height, node.z}}});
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
