#include "CommandGauges.h"

#include "Format.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float PulseSpeed = 7;

        bool TalksTo(const Remote& remote, const std::string& id)
        {
            return std::find(remote.commands.begin(), remote.commands.end(), id) != remote.commands.end();
        }
    }

    bool Live(const CommandState& state)
    {
        return !state.unit.empty() && state.Active();
    }

    float MemoryHeight(double bytes)
    {
        return bytes <= 0 ? 0 : 0.12f + 0.42f * static_cast<float>(std::log10(1 + bytes / 1e6));
    }

    std::string CommandStatusText(const CommandState& state, int connections, int64_t nowUs)
    {
        switch (state.status)
        {
            case CommandState::Status::Starting:
                return "starting…";
            case CommandState::Status::Running:
            {
                std::string status = "running " + FormatDuration(static_cast<double>(nowUs - state.startedAt) / 1e6) + " · " +
                    FormatSize(state.memoryBytes) + " · " + std::to_string(static_cast<int>(std::round(state.cpuPercent / 5) * 5)) + "% CPU";
                if (connections > 0)
                {
                    status += " · " + std::to_string(connections) + (connections == 1 ? " connection" : " connections");
                }
                return status;
            }
            case CommandState::Status::Exited:
                return state.exitCode == 0 ? "done" : "failed (" + std::to_string(state.exitCode) + ")";
            case CommandState::Status::Closed:
                return "closed";
        }
        return {};
    }

    void BuildCommandGauges(const District& district, const std::vector<LandCommand>& commands, const std::vector<Remote>& remotes,
        double memTotal, float now, int64_t nowUs, bool dark, LandGeometry& out,
        const std::map<std::string, Vec3>& peerAnchors)
    {
        const std::map<std::string, Vec3> ends = WireEnds(district, remotes, peerAnchors);
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const Vec3 accent = CommandColor(dark);
        for (const LandCommand& command : commands)
        {
            const float x = command.mark.x, z = command.mark.z;
            const CommandState& state = command.state;
            const bool known = !state.unit.empty();
            const bool active = Live(state);
            const float memShare = memTotal > 0 ? static_cast<float>(state.memoryBytes / memTotal) : 0;
            if (command.memory > 0)
            {
                const Vec3 color = Lerp(accent, signals.hot, std::clamp((memShare - 0.15f) / 0.35f, 0.0f, 1.0f));
                out.blocks.push_back(Block(x + 0.72f, 0, z, 0.22f, command.memory, 0.22f, color));
            }
            if (command.cpu > 0)
            {
                out.blocks.push_back(Block(x - 0.72f, 0, z, 0.22f, command.cpu, 0.22f, LoadColor(signals, command.cpu / 1.2f)));
            }
            const float sinceStop = now - command.stoppedAt;
            if (active)
            {
                // About one beat a second.
                const float phase = std::fmod(std::max(0.0f, now) * 0.9f, 1.0f);
                const float beat = std::exp(-phase * 5);
                out.blocks.push_back(Block(x, 0, z, 1.35f + 0.18f * beat, 0.035f, 1.35f + 0.18f * beat, Lighten(accent, 0.15f + beat * 0.45f)));
            }
            else if (known)
            {
                const Vec3 color = state.status == CommandState::Status::Closed ? signals.stone
                    : state.exitCode == 0                                       ? signals.ok
                                                                                : signals.hot;
                const float flash = sinceStop < FlashSeconds ? 1 - sinceStop / FlashSeconds : 0;
                const float size = 1.3f + 0.5f * flash;
                out.blocks.push_back(
                    Block(x, 0, z, size, 0.03f + 0.05f * flash, size, Lerp(Lerp(color, palette.floor, 0.45f), Lighten(color, 0.3f), flash)));
            }

            if (known)
            {
                const TextColors& text = TextColorsFor(dark);
                const Vec3 color = active                                                                 ? text.ok
                    : state.status == CommandState::Status::Exited && state.exitCode != 0 ? text.alert
                                                                                          : palette.subtext;
                out.labels.push_back({CommandStatusText(state, command.connections, nowUs), x, z + 1.4f, 0.22f, color, 1});
            }

            for (const Remote& remote : remotes)
            {
                if (!TalksTo(remote, command.mark.id))
                {
                    continue;
                }
                const Vec3 node = RemoteNodePosition(district, remote.address, ends);
                out.flows.push_back(Flow(x, z, x, node.z, 0.06f, FlowKind::Trace, 0, 0, accent, 0.4f));
                out.flows.push_back(Flow(x - 0.03f, node.z, node.x, node.z, 0.06f, FlowKind::Trace, 0, 0, accent, 0.4f));
            }
        }
    }

    void SpawnCommandPulses(std::vector<Pulse>& pulses, std::vector<LandCommand>& commands, const District& district,
        const std::vector<Remote>& remotes, float now, bool dark, const std::map<std::string, Vec3>& peerAnchors)
    {
        const std::map<std::string, Vec3> ends = WireEnds(district, remotes, peerAnchors);
        const Vec3 accent = CommandColor(dark);
        for (LandCommand& command : commands)
        {
            int count = 0;
            const Remote* target = nullptr;
            for (const Remote& remote : remotes)
            {
                if (TalksTo(remote, command.mark.id))
                {
                    count += remote.count;
                    target = target ? target : &remote;
                }
            }
            if (count > command.connections && target)
            {
                const Vec3 node = RemoteNodePosition(district, target->address, ends);
                AddPulse(pulses, command.mark.x, command.mark.z, command.mark.x, node.z, now, accent, 0.14f);
                AddPulse(pulses, command.mark.x, node.z, node.x, node.z, now + std::fabs(node.z - command.mark.z) / PulseSpeed, accent, 0.14f);
            }
            command.connections = count;
        }
    }
}
