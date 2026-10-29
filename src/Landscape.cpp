#include "Landscape.h"

#include "Format.h"
#include "Theme.h"

#include <glib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace Gibson
{
    namespace
    {
        // Distances back (-z) from the world's rear edge.
        constexpr float DistrictGap = 7;
        constexpr float RiverGap = 10.5f;
        constexpr float WallGap = 4;

        constexpr float PulseSpeed = 7;
        constexpr float FlashSeconds = 3;
        constexpr size_t MaxRemotes = 24;
        constexpr size_t MaxListening = 16;
        constexpr int MaxPulsesPerSample = 10;
        // Below this the river lies still: background chatter costs no frames.
        constexpr double StillRate = 32 * 1024;
        constexpr unsigned SmoothMs = 33;
        constexpr unsigned HeartbeatMs = 83;

        constexpr float CoreRingHeight = 0.15f;
        constexpr float CoreRingStep = 0.2f;
        constexpr float PlinthHeight = 0.2f;
        constexpr float WallWidth = 4.5f;
        constexpr float WallGapX = 0.8f;
        constexpr float WallHeight = 2.4f;
        constexpr float LabelHeight = 0.28f;
        constexpr float SignHeight = 0.34f;
        constexpr float SocketHeight = 0.3f;
        constexpr float SocketRing = 1.8f;

        uint32_t Hash(const std::string& text, uint32_t seed = 2166136261u)
        {
            uint32_t h = seed;
            for (unsigned char c : text)
            {
                h = (h ^ c) * 16777619u;
            }
            return h;
        }

        float Unit(uint32_t h)
        {
            return (h % 10000) / 10000.0f;
        }

        Vec3 Lighten(Vec3 c, float amount)
        {
            return c + (Vec3{1, 1, 1} - c) * std::clamp(amount, 0.0f, 1.0f);
        }

        BlockInstance Block(float x, float y, float z, float sx, float sy, float sz, Vec3 color)
        {
            return {{x, y, z}, {sx, std::max(0.001f, sy), sz}, {color.x, color.y, color.z}};
        }

        FlowInstance Flow(float x0, float z0, float x1, float z1, float width, FlowKind kind, float speed, float phase, Vec3 color, float alpha)
        {
            return {{x0, z0, x1, z1}, {width, static_cast<float>(kind), speed, phase}, {color.x, color.y, color.z, alpha}};
        }

        // Load colors: stone when idle, the trace color by half load, hot at full.
        Vec3 LoadColor(const Signals& s, float load)
        {
            return load <= 0.5f ? Lerp(s.stone, s.trace, load / 0.5f) : Lerp(s.trace, s.hot, (load - 0.5f) / 0.5f);
        }

        // Log scales: 32 kB/s is a trickle, 10 MB/s a flood; below a trickle
        // the lane stays thin and still.
        float LaneWidth(double rate)
        {
            return rate < StillRate ? 0.35f : std::min(3.5f, 0.35f + 0.6f * static_cast<float>(std::log10(rate / StillRate)) + 0.25f);
        }

        std::string RateText(double rate)
        {
            return rate < StillRate ? "quiet" : FormatRate(rate);
        }

        float LaneSpeed(double rate)
        {
            return rate < StillRate ? 0 : 0.8f + 1.1f * static_cast<float>(std::log10(rate / 1024));
        }

        float MemoryHeight(double bytes)
        {
            return bytes <= 0 ? 0 : 0.12f + 0.42f * static_cast<float>(std::log10(1 + bytes / 1e6));
        }

        // Never-run commands have no unit and are not active.
        bool Live(const CommandState& state)
        {
            return !state.unit.empty() && state.Active();
        }

        // Follows `target` in whole steps, and only once it has moved a full
        // step away, so jitter around a boundary never redraws.
        void Snap(float& value, float target, float step)
        {
            if (std::fabs(target - value) >= step)
            {
                value = std::round(target / step) * step;
            }
        }

        std::string Percent(double fraction)
        {
            return std::to_string(static_cast<int>(std::round(fraction * 100))) + "%";
        }
    }

    void Landscape::SetTheme(bool dark)
    {
        m_dark = dark;
        m_dirty = true;
        UpdateSky();
    }

    void Landscape::SetArea(const Layout* layout)
    {
        m_hasArea = layout != nullptr;
        if (layout)
        {
            m_cx = layout->centerX;
            m_cz = layout->centerZ;
            m_width = layout->width;
            m_depth = layout->depth;
        }
        else
        {
            m_pulses.clear();
        }
        m_dirty = true;
    }

    Vec3 Landscape::NodePosition(const std::string& address) const
    {
        const float back = m_cz - m_depth / 2;
        const float ox = m_cx, oz = back - DistrictGap;
        // The back half-circle, so traces fan away from the world.
        const float angle = Pi * (1.08f + 0.84f * Unit(Hash(address)));
        const float radius = 3 + 3.4f * Unit(Hash(address, 7));
        return {ox + std::cos(angle) * radius, 0, oz + std::sin(angle) * radius};
    }

    void Landscape::Route(Vec3 node, float& sx, float& sz, float& cx, float& cz) const
    {
        const float back = m_cz - m_depth / 2;
        const float ox = m_cx, oz = back - DistrictGap;
        const float side = std::clamp((node.x - ox) / 6.4f, -1.0f, 1.0f);
        sx = ox + side * 0.8f;
        sz = oz - 0.9f;
        cx = sx;
        cz = node.z;
    }

    void Landscape::AddPulse(float x0, float z0, float x1, float z1, float start, Vec3 color, float width)
    {
        const float duration = std::max(0.12f, std::hypot(x1 - x0, z1 - z0) / PulseSpeed);
        m_pulses.push_back({x0, z0, x1, z1, start, duration, color, width});
    }

    void Landscape::AddRoutePulse(Vec3 node, bool outward, float start, Vec3 color)
    {
        float sx, sz, cx, cz;
        Route(node, sx, sz, cx, cz);
        const float first = std::max(0.12f, std::fabs(cz - sz) / PulseSpeed);
        const float second = std::max(0.12f, std::fabs(node.x - cx) / PulseSpeed);
        if (outward)
        {
            AddPulse(sx, sz, cx, cz, start, color, 0.16f);
            AddPulse(cx, cz, node.x, node.z, start + first, color, 0.16f);
        }
        else
        {
            AddPulse(node.x, node.z, cx, cz, start, color, 0.16f);
            AddPulse(cx, cz, sx, sz, start + second, color, 0.16f);
        }
    }

    void Landscape::SetSnapshot(const SystemSnapshot& snapshot, float now)
    {
        const bool first = !m_hasSnapshot;
        m_snapshot = snapshot;
        m_hasSnapshot = true;
        const Signals& signals = SignalsFor(m_dark);

        Snap(m_mem, snapshot.memTotal > 0 ? static_cast<float>(snapshot.memUsed / snapshot.memTotal) : 0, 0.01f);
        Snap(m_swap, snapshot.swapTotal > 0 ? static_cast<float>(snapshot.swapUsed / snapshot.swapTotal) : 0, 0.01f);
        Snap(m_pressure, static_cast<float>(std::min(1.0, snapshot.memPressure / 20)), 0.05f);
        Snap(m_cpu, snapshot.cpu, 0.05f);
        m_cores.resize(snapshot.cores.size());
        for (size_t i = 0; i < snapshot.cores.size(); ++i)
        {
            Snap(m_cores[i], snapshot.cores[i], 0.1f);
        }
        Snap(m_rxWidth, LaneWidth(snapshot.rxRate), 0.1f);
        Snap(m_txWidth, LaneWidth(snapshot.txRate), 0.1f);
        m_rxSpeed = LaneSpeed(snapshot.rxRate);
        m_txSpeed = LaneSpeed(snapshot.txRate);
        m_diskFill.resize(snapshot.disks.size());
        m_diskIo.resize(snapshot.disks.size());
        for (size_t i = 0; i < snapshot.disks.size(); ++i)
        {
            const Disk& disk = snapshot.disks[i];
            Snap(m_diskFill[i], disk.total > 0 ? static_cast<float>(disk.used / disk.total) : 0, 0.005f);
            Snap(m_diskIo[i], std::min(0.35f, static_cast<float>(std::log10(1 + disk.ioRate / 1e6)) * 0.15f), 0.07f);
        }

        // Which command owns each socket.
        std::map<uint64_t, std::string> owners;
        for (const Command& command : m_commands)
        {
            for (uint64_t inode : command.state.sockets)
            {
                owners[inode] = command.mark.id;
            }
        }

        // Hosts, busiest first.
        std::map<std::string, Remote> byAddress;
        for (const Socket& socket : snapshot.sockets)
        {
            Remote& remote = byAddress[socket.remote];
            remote.address = socket.remote;
            ++remote.count;
            remote.established += socket.established ? 1 : 0;
            remote.incoming = remote.incoming || !socket.outgoing;
            if (std::find(remote.ports.begin(), remote.ports.end(), socket.remotePort) == remote.ports.end() && remote.ports.size() < 4)
            {
                remote.ports.push_back(socket.outgoing ? socket.remotePort : socket.localPort);
            }
            if (auto owner = owners.find(socket.inode); owner != owners.end() &&
                std::find(remote.commands.begin(), remote.commands.end(), owner->second) == remote.commands.end())
            {
                remote.commands.push_back(owner->second);
            }
        }
        std::set<std::string> before;
        for (const Remote& remote : m_remotes)
        {
            before.insert(remote.address);
        }
        m_remotes.clear();
        for (auto& [address, remote] : byAddress)
        {
            m_remotes.push_back(std::move(remote));
        }
        std::stable_sort(m_remotes.begin(), m_remotes.end(), [](const Remote& a, const Remote& b) { return a.count > b.count; });
        if (m_remotes.size() > MaxRemotes)
        {
            m_remotes.resize(MaxRemotes);
        }

        // Pulses: new hosts first, then the rest of the new connections on
        // hosts picked at random; incoming ones run inward.
        if (!first && m_hasArea)
        {
            int budget = MaxPulsesPerSample;
            float start = now;
            int outward = snapshot.activeOpens;
            for (const Remote& remote : m_remotes)
            {
                if (budget > 0 && !before.count(remote.address) && !remote.incoming)
                {
                    AddRoutePulse(NodePosition(remote.address), true, start, Lighten(signals.trace, 0.35f));
                    start += 0.12f;
                    --budget;
                    --outward;
                }
            }
            if (!m_remotes.empty())
            {
                for (; outward > 0 && budget > 0; --outward, --budget)
                {
                    const Remote& remote = m_remotes[g_random_int_range(0, static_cast<int>(m_remotes.size()))];
                    AddRoutePulse(NodePosition(remote.address), true, start, Lighten(signals.trace, 0.35f));
                    start += 0.12f;
                }
                std::vector<const Remote*> incoming;
                for (const Remote& remote : m_remotes)
                {
                    if (remote.incoming)
                    {
                        incoming.push_back(&remote);
                    }
                }
                for (int i = 0; i < snapshot.passiveOpens && budget > 0; ++i, --budget)
                {
                    const Remote& remote = incoming.empty() ? m_remotes[g_random_int_range(0, static_cast<int>(m_remotes.size()))]
                                                            : *incoming[g_random_int_range(0, static_cast<int>(incoming.size()))];
                    AddRoutePulse(NodePosition(remote.address), false, start, signals.up);
                    start += 0.12f;
                }
            }
            // Failed attempts and resets: short red sparks off the core.
            const float back = m_cz - m_depth / 2;
            const float ox = m_cx, oz = back - DistrictGap;
            for (int i = 0; i < std::min(6, snapshot.attemptFails + snapshot.resets); ++i)
            {
                const float angle = Pi * (1.05f + 0.9f * static_cast<float>(g_random_double()));
                AddPulse(ox + std::cos(angle) * 1.1f, oz + std::sin(angle) * 1.1f, ox + std::cos(angle) * 3.4f, oz + std::sin(angle) * 3.4f,
                    now + i * 0.15f, signals.hot, 0.2f);
            }
            // A command that opened connections sends a pulse to its first host.
            for (Command& command : m_commands)
            {
                int count = 0;
                const Remote* target = nullptr;
                for (const Remote& remote : m_remotes)
                {
                    if (std::find(remote.commands.begin(), remote.commands.end(), command.mark.id) != remote.commands.end())
                    {
                        count += remote.count;
                        target = target ? target : &remote;
                    }
                }
                if (count > command.connections && target)
                {
                    const Vec3 node = NodePosition(target->address);
                    AddPulse(command.mark.x, command.mark.z, command.mark.x, node.z, now, AccentColor(Kind::Command, m_dark), 0.14f);
                    AddPulse(command.mark.x, node.z, node.x, node.z, now + std::fabs(node.z - command.mark.z) / PulseSpeed,
                        AccentColor(Kind::Command, m_dark), 0.14f);
                }
                command.connections = count;
            }
        }
        Refresh(now);
    }

    void Landscape::Refresh(float now)
    {
        // Redraw only when something visible actually changed.
        const auto blocks = m_blocks;
        const auto flows = m_flows;
        const std::string labels = LabelsKey();
        const Vec3 horizon = m_horizon, zenith = m_zenith;
        UpdateSky();
        Rebuild(now);
        auto same = [](const auto& a, const auto& b) {
            return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
        };
        const bool sky = horizon.x == m_horizon.x && horizon.y == m_horizon.y && horizon.z == m_horizon.z && zenith.x == m_zenith.x &&
            zenith.y == m_zenith.y && zenith.z == m_zenith.z;
        if (!same(blocks, m_blocks) || !same(flows, m_flows) || labels != LabelsKey() || !sky)
        {
            m_dirty = true;
        }
    }

    void Landscape::SetCommands(std::vector<CommandMark> marks, const CommandRunner& runner, float now)
    {
        std::vector<Command> commands;
        for (CommandMark& mark : marks)
        {
            Command command;
            for (const Command& old : m_commands)
            {
                if (old.mark.id == mark.id)
                {
                    command = old;
                }
            }
            command.mark = std::move(mark);
            const bool wasActive = Live(command.state);
            if (const CommandState* state = runner.State(command.mark.id))
            {
                command.state = *state;
            }
            if (wasActive && !Live(command.state))
            {
                command.stoppedAt = now;
            }
            const bool active = Live(command.state);
            Snap(command.memory, active ? MemoryHeight(command.state.memoryBytes) : 0, 0.02f);
            Snap(command.cpu, active ? std::min(1.6f, static_cast<float>(command.state.cpuPercent) / 100 * 1.2f) : 0, 0.06f);
            commands.push_back(std::move(command));
        }
        m_commands = std::move(commands);
        m_dirty = true;
    }

    void Landscape::SetLinks(std::vector<LinkMark> links)
    {
        m_links = std::move(links);
        m_dirty = true;
    }

    void Landscape::UpdateSky()
    {
        const Palette& palette = PaletteFor(m_dark);
        const Signals& signals = SignalsFor(m_dark);
        Vec3 horizon = Pressure(palette.background, signals, m_mem);
        horizon = Lerp(horizon, signals.haze, m_swap * 0.5f);
        const Vec3 calmTop = m_dark ? Hex(0x131417) : Hex(0xe2e7ec);
        Vec3 zenith = Lerp(horizon, calmTop, 0.65f);
        zenith = zenith * (1 - 0.45f * m_pressure);
        horizon = horizon * (1 - 0.15f * m_pressure);
        m_horizon = horizon;
        m_zenith = zenith;
    }

    bool Landscape::Step(float now, GlRenderer& renderer)
    {
        bool beating = false;
        for (const Command& command : m_commands)
        {
            beating = beating || Live(command.state) || now - command.stoppedAt < FlashSeconds;
        }
        const size_t pulses = m_pulses.size();
        std::erase_if(m_pulses, [&](const Pulse& pulse) { return now > pulse.start + pulse.duration; });
        if (pulses != m_pulses.size())
        {
            m_dirty = true;
        }
        if (beating || m_dirty)
        {
            Rebuild(now);
            Upload(renderer);
            m_dirty = false;
        }
        return NeedsFrames(now);
    }

    bool Landscape::NeedsFrames(float now) const
    {
        if (m_dirty)
        {
            return true;
        }
        if (!m_hasArea)
        {
            return false;
        }
        if (m_rxSpeed > 0 || m_txSpeed > 0 || !m_pulses.empty())
        {
            return true;
        }
        for (const Command& command : m_commands)
        {
            if (Live(command.state) || now - command.stoppedAt < FlashSeconds)
            {
                return true;
            }
        }
        return false;
    }

    unsigned Landscape::FrameIntervalMs(float now) const
    {
        if (m_hasArea && (m_rxSpeed > 0 || m_txSpeed > 0 || !m_pulses.empty()))
        {
            return SmoothMs;
        }
        for (const Command& command : m_commands)
        {
            if (now - command.stoppedAt < FlashSeconds)
            {
                return SmoothMs;
            }
        }
        return HeartbeatMs;
    }

    void Landscape::Rebase(float seconds)
    {
        for (Pulse& pulse : m_pulses)
        {
            pulse.start -= seconds;
        }
        for (Command& command : m_commands)
        {
            command.stoppedAt -= seconds;
        }
        m_dirty = true;
    }

    void Landscape::Rebuild(float now)
    {
        m_blocks.clear();
        m_flows.clear();
        m_labels.clear();
        m_boxes.clear();
        if (!m_hasArea)
        {
            return;
        }
        const Palette& palette = PaletteFor(m_dark);
        const Signals& signals = SignalsFor(m_dark);
        const Vec3 commandAccent = AccentColor(Kind::Command, m_dark);

        // Symlinks point at their targets with a dashed line.
        for (const LinkMark& link : m_links)
        {
            m_flows.push_back(Flow(link.x0, link.z0, link.x1, link.z1, 0.06f, FlowKind::Dashes, 0, 0, AccentColor(Kind::Other, m_dark), 0.7f));
        }

        // Command gauges: memory on the right, CPU on the left, a heartbeat
        // plate underneath while running, and a flash when it stops.
        for (const Command& command : m_commands)
        {
            const float x = command.mark.x, z = command.mark.z;
            const CommandState& state = command.state;
            const bool known = !state.unit.empty();
            const bool active = Live(state);
            const float memShare = m_snapshot.memTotal > 0 ? static_cast<float>(state.memoryBytes / m_snapshot.memTotal) : 0;
            if (command.memory > 0)
            {
                const Vec3 color = Lerp(commandAccent, signals.hot, std::clamp((memShare - 0.15f) / 0.35f, 0.0f, 1.0f));
                m_blocks.push_back(Block(x + 0.72f, 0, z, 0.22f, command.memory, 0.22f, color));
            }
            if (command.cpu > 0)
            {
                m_blocks.push_back(Block(x - 0.72f, 0, z, 0.22f, command.cpu, 0.22f, LoadColor(signals, command.cpu / 1.2f)));
            }
            const float sinceStop = now - command.stoppedAt;
            if (active)
            {
                // About one beat a second.
                const float phase = std::fmod(std::max(0.0f, now) * 0.9f, 1.0f);
                const float beat = std::exp(-phase * 5);
                m_blocks.push_back(Block(x, 0, z, 1.35f + 0.18f * beat, 0.035f, 1.35f + 0.18f * beat, Lighten(commandAccent, 0.15f + beat * 0.45f)));
            }
            else if (known)
            {
                const Vec3 color = state.status == CommandState::Status::Closed ? signals.stone
                    : state.exitCode == 0                                       ? signals.ok
                                                                                : signals.hot;
                const float flash = sinceStop < FlashSeconds ? 1 - sinceStop / FlashSeconds : 0;
                const float size = 1.3f + 0.5f * flash;
                m_blocks.push_back(Block(x, 0, z, size, 0.03f + 0.05f * flash, size, Lerp(Lerp(color, palette.floor, 0.45f), Lighten(color, 0.3f), flash)));
            }

            if (known)
            {
                // Finished states say how, not when: the hover card has the time,
                // and a ticking "ago" here would redraw every second.
                std::string status;
                switch (state.status)
                {
                    case CommandState::Status::Starting:
                        status = "starting…";
                        break;
                    case CommandState::Status::Running:
                        status = "running " + FormatDuration((g_get_real_time() - state.startedAt) / 1e6) + " · " + FormatSize(state.memoryBytes) +
                            " · " + std::to_string(static_cast<int>(std::round(state.cpuPercent / 5) * 5)) + "% CPU";
                        if (command.connections > 0)
                        {
                            status += " · " + std::to_string(command.connections) + (command.connections == 1 ? " connection" : " connections");
                        }
                        break;
                    case CommandState::Status::Exited:
                        status = state.exitCode == 0 ? "done" : "failed (" + std::to_string(state.exitCode) + ")";
                        break;
                    case CommandState::Status::Closed:
                        status = "closed";
                        break;
                }
                const Vec3 color = active ? commandAccent : state.status == CommandState::Status::Exited && state.exitCode != 0 ? signals.hot : palette.subtext;
                m_labels.push_back({status, x, z + 1.4f, 0.22f, color, 1});
            }

            // Traces to the hosts it talks to.
            for (const Remote& remote : m_remotes)
            {
                if (std::find(remote.commands.begin(), remote.commands.end(), command.mark.id) == remote.commands.end())
                {
                    continue;
                }
                const Vec3 node = NodePosition(remote.address);
                m_flows.push_back(Flow(x, z, x, node.z, 0.06f, FlowKind::Trace, 0, 0, commandAccent, 0.4f));
                m_flows.push_back(Flow(x - 0.03f, node.z, node.x, node.z, 0.06f, FlowKind::Trace, 0, 0, commandAccent, 0.4f));
            }
        }

        if (!m_hasSnapshot)
        {
            return;
        }

        const float back = m_cz - m_depth / 2;
        const float ox = m_cx, oz = back - DistrictGap;
        const SystemSnapshot& s = m_snapshot;

        // The obelisk: a plinth, one ring per core, a cap.
        m_blocks.push_back(Block(ox, 0, oz, 2.1f, PlinthHeight, 2.1f, signals.stone));
        float y = PlinthHeight + 0.03f;
        for (float core : m_cores)
        {
            const float width = 0.95f + core * 0.55f;
            m_blocks.push_back(Block(ox, y, oz, width, CoreRingHeight, width, LoadColor(signals, core)));
            y += CoreRingStep;
        }
        m_blocks.push_back(Block(ox, y, oz, 0.6f, 0.3f, 0.6f, Lerp(signals.stone, m_horizon, 0.5f)));
        const float obeliskTop = y + 0.3f;

        // Listening ports: sockets around the base, facing the world.
        const size_t ports = std::min(s.listening.size(), MaxListening);
        for (size_t i = 0; i < ports; ++i)
        {
            const float angle = Pi * (0.12f + 0.76f * (ports == 1 ? 0.5f : static_cast<float>(i) / (ports - 1)));
            const float px = ox + std::cos(angle) * SocketRing, pz = oz + std::sin(angle) * SocketRing;
            m_blocks.push_back(Block(px, 0, pz, 0.22f, SocketHeight, 0.22f, signals.ok));
            m_labels.push_back({std::to_string(s.listening[i]), px, pz, SignHeight, signals.ok, 1, true, SocketHeight + 0.06f});
            m_boxes.push_back({{px - 0.15f, 0, pz - 0.15f}, {px + 0.15f, SocketHeight, pz + 0.15f},
                {"Port " + std::to_string(s.listening[i]), "Something on this machine is listening here", {px, SocketHeight, pz}}});
        }

        std::string busiest;
        float peak = 0;
        for (size_t i = 0; i < s.cores.size(); ++i)
        {
            if (s.cores[i] >= peak)
            {
                peak = s.cores[i];
                busiest = std::to_string(i);
            }
        }
        m_labels.push_back({"CPU " + Percent(m_cpu) + "  ·  memory " + Percent(m_mem), ox, oz + 1.9f + 0.6f,
            LabelHeight, palette.subtext, 1});
        m_boxes.push_back({{ox - 1.05f, 0, oz - 1.05f}, {ox + 1.05f, obeliskTop, oz + 1.05f},
            {"System",
                "CPU " + Percent(s.cpu) + " over " + std::to_string(s.cores.size()) + " cores, busiest " + Percent(peak) + "\n" + "Memory " +
                    FormatSize(s.memUsed) + " of " + FormatSize(s.memTotal) + " · swap " + FormatSize(s.swapUsed) + " · pressure " +
                    std::to_string(static_cast<int>(s.memPressure)) + "%",
                {ox, obeliskTop, oz}}});

        // Hosts and the traces to them.
        int labelled = 0;
        for (const Remote& remote : m_remotes)
        {
            const Vec3 node = NodePosition(remote.address);
            float sx, sz, cx, cz;
            Route(node, sx, sz, cx, cz);
            const bool pending = remote.established == 0;
            const Vec3 color = pending ? AccentColor(Kind::Other, m_dark) : remote.incoming ? signals.up : signals.trace;
            const float alpha = std::min(0.95f, 0.45f + 0.08f * remote.count);
            m_flows.push_back(Flow(sx, sz, cx, cz, 0.07f, pending ? FlowKind::Dashes : FlowKind::Trace, 0, 0, color, alpha));
            m_flows.push_back(Flow(cx, cz, node.x, node.z, 0.07f, pending ? FlowKind::Dashes : FlowKind::Trace, 0, 0, color, alpha));
            const float size = 0.3f + 0.05f * std::min(remote.count, 8);
            const float height = 0.16f + 0.05f * std::min(remote.count, 8);
            m_blocks.push_back(Block(node.x, 0, node.z, size, height, size, Lighten(color, 0.1f)));

            std::string ports;
            for (int port : remote.ports)
            {
                ports += (ports.empty() ? "port " : ", ") + std::to_string(port);
            }
            std::string detail = std::to_string(remote.count) + (remote.count == 1 ? " connection" : " connections") +
                (pending ? ", still connecting" : remote.established < remote.count ? ", some connecting" : "") +
                (remote.incoming ? " (incoming)" : "") + " · " + ports;
            m_boxes.push_back({{node.x - size / 2, 0, node.z - size / 2}, {node.x + size / 2, height, node.z + size / 2},
                {remote.address, detail, {node.x, height, node.z}}});
            if (labelled < 6)
            {
                m_labels.push_back({remote.address, node.x, node.z + size / 2 + 0.25f, 0.2f, palette.subtext, 0.85f});
                ++labelled;
            }
        }

        // Pulses in flight.
        for (const Pulse& pulse : m_pulses)
        {
            m_flows.push_back(Flow(pulse.x0, pulse.z0, pulse.x1, pulse.z1, pulse.width, FlowKind::Pulse, pulse.duration, pulse.start, pulse.color, 1));
        }

        // The river: download lane nearer, upload lane behind, on a bed.
        const float zr = oz - RiverGap;
        const float reach = std::max(70.0f, m_width / 2 + 40);
        const float gap = 0.25f;
        const float bed = m_rxWidth + m_txWidth + gap + 0.9f;
        m_flows.push_back(Flow(ox - reach, zr, ox + reach, zr, bed, FlowKind::Trace, 0, 0, signals.haze, m_dark ? 0.35f : 0.5f));
        const float zDown = zr + gap / 2 + m_rxWidth / 2;
        const float zUp = zr - gap / 2 - m_txWidth / 2;
        m_flows.push_back(Flow(ox - reach, zDown, ox + reach, zDown, m_rxWidth, FlowKind::Water, m_rxSpeed, 0, signals.down, 0.85f));
        m_flows.push_back(Flow(ox + reach, zUp, ox - reach, zUp, m_txWidth, FlowKind::Water, m_txSpeed, 0, signals.up, 0.85f));
        m_labels.push_back({"↓ " + RateText(s.rxRate), ox - 3, zr + bed / 2 + 0.45f, LabelHeight, signals.down, 1});
        m_labels.push_back({"↑ " + RateText(s.txRate), ox + 3, zr + bed / 2 + 0.45f, LabelHeight, signals.up, 1});
        m_boxes.push_back({{ox - reach, 0, zr - bed / 2}, {ox + reach, 0.25f, zr + bed / 2},
            {"Network",
                "↓ " + FormatRate(s.rxRate) + "  ↑ " + FormatRate(s.txRate) + "\n" + std::to_string(s.sockets.size()) + " connections to " +
                    std::to_string(m_remotes.size()) + " hosts · " + std::to_string(s.listening.size()) + " listening ports",
                {ox, 0.25f, zr}}});

        // The wall: one section per disk.
        const float zw = zr - bed / 2 - WallGap;
        const size_t disks = std::min(s.disks.size(), m_diskFill.size());
        const float span = disks * WallWidth + (disks > 0 ? (disks - 1) * WallGapX : 0);
        for (size_t i = 0; i < disks; ++i)
        {
            const Disk& disk = s.disks[i];
            const float fill = m_diskFill[i];
            const float x = ox - span / 2 + WallWidth / 2 + i * (WallWidth + WallGapX);
            const float io = m_diskIo[i];
            m_blocks.push_back(Block(x, 0, zw, WallWidth, WallHeight, 0.35f, signals.stone));
            const Vec3 color = Lighten(Lerp(signals.trace, signals.hot, std::clamp((fill - 0.7f) / 0.25f, 0.0f, 1.0f)), io);
            m_blocks.push_back(Block(x, 0, zw + 0.06f, WallWidth - 0.3f, 0.06f + (WallHeight - 0.2f) * fill, 0.4f, color));
            m_labels.push_back({disk.path + "  ·  " + Percent(fill) + " of " + FormatSize(disk.total), x, zw + 0.75f, LabelHeight, palette.subtext, 1});
            m_boxes.push_back({{x - WallWidth / 2, 0, zw - 0.2f}, {x + WallWidth / 2, WallHeight, zw + 0.3f},
                {disk.path, FormatSize(disk.used) + " of " + FormatSize(disk.total) + " used (" + Percent(fill) + ")\n" + FormatRate(disk.ioRate) + " disk I/O",
                    {x, WallHeight, zw}}});
        }
    }

    void Landscape::Upload(GlRenderer& renderer)
    {
        renderer.SetLandBlocks(m_blocks);
        renderer.SetFlows(m_flows);
        if (m_rectsKey == LabelsKey() && m_rects.size() == m_labels.size())
        {
            std::vector<QuadInstance> quads;
            quads.reserve(m_labels.size());
            m_signs.clear();
            for (size_t i = 0; i < m_labels.size(); ++i)
            {
                const Label& label = m_labels[i];
                const AtlasRect& r = m_rects[i];
                const float w = label.height * r.w / std::max(1, r.h);
                const float u0 = static_cast<float>(r.x) / m_atlasWidth, v0 = static_cast<float>(r.y) / m_atlasHeight;
                const float u1 = static_cast<float>(r.x + r.w) / m_atlasWidth, v1 = static_cast<float>(r.y + r.h) / m_atlasHeight;
                if (label.standing)
                {
                    m_signs.push_back({{label.x, label.y, label.z}, w, label.height, {u0, v0, u1, v1},
                        {label.color.x, label.color.y, label.color.z, label.alpha}});
                    continue;
                }
                quads.push_back({{label.x, 0.012f, label.z}, {w / 2, 0, 0}, {0, 0, -label.height / 2}, {u0, v0, u1, v1},
                    {label.color.x, label.color.y, label.color.z, label.alpha}});
            }
            renderer.SetLandText(std::move(quads));
            if (m_signs.empty())
            {
                renderer.SetLandSigns({});
            }
        }
        else if (m_labels.empty())
        {
            m_signs.clear();
            renderer.SetLandText({});
            renderer.SetLandSigns({});
        }
    }

    std::vector<TextRequest> Landscape::LabelRequests() const
    {
        std::vector<TextRequest> requests;
        requests.reserve(m_labels.size());
        for (const Label& label : m_labels)
        {
            requests.push_back({label.text, 32, false, 0});
        }
        return requests;
    }

    std::string Landscape::LabelsKey() const
    {
        std::string key;
        for (const Label& label : m_labels)
        {
            key += label.text;
            key += '\n';
        }
        return key;
    }

    void Landscape::SetLabelRects(const TextImage& image, const std::string& key, GlRenderer& renderer)
    {
        m_rectsKey = key;
        m_rects = image.rects;
        m_atlasWidth = image.width;
        m_atlasHeight = image.height;
        Upload(renderer);
    }

    std::optional<LandPick> Landscape::Pick(const Ray& ray) const
    {
        std::optional<LandPick> best;
        float bestT = 1e30f;
        for (const Box& box : m_boxes)
        {
            const float t = IntersectBox(ray, box.min, box.max);
            if (t >= 0 && t < bestT)
            {
                bestT = t;
                best = box.pick;
            }
        }
        return best;
    }
}
