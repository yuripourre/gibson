#include "Landscape.h"

#include "Obelisk.h"
#include "Theme.h"
#include "Wall.h"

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
        constexpr size_t MaxRemotes = 24;
        constexpr unsigned SmoothMs = 33;
        constexpr unsigned HeartbeatMs = 83;
    }

    Landscape::Landscape()
        : m_random{[]() { return g_random_double(); }}
    {
    }

    void Landscape::SetTheme(bool dark)
    {
        m_dark = dark;
        m_dirty = true;
        m_sky = SkyFor(m_dark, m_mem, m_swap, m_pressure);
    }

    void Landscape::SetArea(const Layout* layout)
    {
        m_hasArea = layout != nullptr;
        if (layout)
        {
            m_district = DistrictBehind(layout->centerX, layout->centerZ, layout->width, layout->depth);
        }
        else
        {
            m_pulses.clear();
        }
        m_dirty = true;
    }

    void Landscape::SetSnapshot(const SystemSnapshot& snapshot, float now)
    {
        const bool first = !m_hasSnapshot;
        m_snapshot = snapshot;
        m_hasSnapshot = true;

        Snap(m_mem, snapshot.memTotal > 0 ? static_cast<float>(snapshot.memUsed / snapshot.memTotal) : 0, 0.01f);
        Snap(m_swap, snapshot.swapTotal > 0 ? static_cast<float>(snapshot.swapUsed / snapshot.swapTotal) : 0, 0.01f);
        Snap(m_pressure, static_cast<float>(std::min(1.0, snapshot.memPressure / 20)), 0.05f);
        Snap(m_cpu, snapshot.cpu, 0.05f);
        m_cores.resize(snapshot.cores.size());
        for (size_t i = 0; i < snapshot.cores.size(); ++i)
        {
            Snap(m_cores[i], snapshot.cores[i], 0.1f);
        }
        Snap(m_lanes.downWidth, LaneWidth(snapshot.rxRate), 0.1f);
        Snap(m_lanes.upWidth, LaneWidth(snapshot.txRate), 0.1f);
        m_lanes.downSpeed = LaneSpeed(snapshot.rxRate);
        m_lanes.upSpeed = LaneSpeed(snapshot.txRate);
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
        for (const LandCommand& command : m_commands)
        {
            for (uint64_t inode : command.state.sockets)
            {
                owners[inode] = command.mark.id;
            }
        }
        std::set<std::string> known;
        for (const Remote& remote : m_remotes)
        {
            known.insert(remote.address);
        }
        m_remotes = AggregateRemotes(snapshot.sockets, owners, MaxRemotes);

        if (!first && m_hasArea)
        {
            SpawnConnectionPulses(m_pulses, m_district, m_remotes, known, snapshot, now, SignalsFor(m_dark), m_random);
            SpawnCommandPulses(m_pulses, m_commands, m_district, m_remotes, now, m_dark);
        }
        Refresh(now);
    }

    void Landscape::Refresh(float now)
    {
        // Redraw only when something visible actually changed.
        const auto blocks = m_geometry.blocks;
        const auto flows = m_geometry.flows;
        const std::string labels = LabelsKey();
        const SkyColors sky = m_sky;
        m_sky = SkyFor(m_dark, m_mem, m_swap, m_pressure);
        Rebuild(now);
        auto same = [](const auto& a, const auto& b) {
            return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
        };
        const auto sameColor = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        if (!same(blocks, m_geometry.blocks) || !same(flows, m_geometry.flows) || labels != LabelsKey() ||
            !sameColor(sky.horizon, m_sky.horizon) || !sameColor(sky.zenith, m_sky.zenith))
        {
            m_dirty = true;
        }
    }

    void Landscape::SetCommands(std::vector<CommandMark> marks, const CommandRunner& runner, float now)
    {
        std::vector<LandCommand> commands;
        for (CommandMark& mark : marks)
        {
            LandCommand command;
            for (const LandCommand& old : m_commands)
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

    bool Landscape::Animating(float now) const
    {
        for (const LandCommand& command : m_commands)
        {
            if (Live(command.state) || now - command.stoppedAt < FlashSeconds)
            {
                return true;
            }
        }
        return false;
    }

    bool Landscape::Step(float now, GlRenderer& renderer)
    {
        const size_t pulses = m_pulses.size();
        std::erase_if(m_pulses, [&](const Pulse& pulse) { return now > pulse.start + pulse.duration; });
        if (pulses != m_pulses.size())
        {
            m_dirty = true;
        }
        if (Animating(now) || m_dirty)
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
        return m_lanes.downSpeed > 0 || m_lanes.upSpeed > 0 || !m_pulses.empty() || Animating(now);
    }

    unsigned Landscape::FrameIntervalMs(float now) const
    {
        if (m_hasArea && (m_lanes.downSpeed > 0 || m_lanes.upSpeed > 0 || !m_pulses.empty()))
        {
            return SmoothMs;
        }
        for (const LandCommand& command : m_commands)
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
        for (LandCommand& command : m_commands)
        {
            command.stoppedAt -= seconds;
        }
        m_dirty = true;
    }

    void Landscape::Rebuild(float now)
    {
        m_geometry = {};
        if (!m_hasArea)
        {
            return;
        }

        // Symlinks point at their targets with a dashed line.
        for (const LinkMark& link : m_links)
        {
            m_geometry.flows.push_back(
                Flow(link.x0, link.z0, link.x1, link.z1, 0.06f, FlowKind::Dashes, 0, 0, AccentColor(Kind::Other, m_dark), 0.7f));
        }
        BuildCommandGauges(m_district, m_commands, m_remotes, m_snapshot.memTotal, now, g_get_real_time(), m_dark, m_geometry);
        if (!m_hasSnapshot)
        {
            return;
        }
        BuildObelisk(m_district, m_cores, m_cpu, m_mem, m_snapshot, m_sky.horizon, m_dark, m_geometry);
        BuildSockets(m_district, m_snapshot.listening, m_dark, m_geometry);
        BuildCircuits(m_district, m_remotes, m_pulses, m_dark, m_geometry);
        const float riverBack = BuildRiver(m_district, m_lanes, m_snapshot, m_remotes.size(), m_dark, m_geometry);
        BuildWall(m_district, riverBack, m_snapshot.disks, m_diskFill, m_diskIo, m_dark, m_geometry);
    }

    void Landscape::Upload(GlRenderer& renderer)
    {
        renderer.SetLandBlocks(m_geometry.blocks);
        renderer.SetFlows(m_geometry.flows);
        if (m_rectsKey == LabelsKey() && m_rects.size() == m_geometry.labels.size())
        {
            LabelQuads quads = QuadsForLabels(m_geometry.labels, m_rects, m_atlasWidth, m_atlasHeight);
            m_signs = std::move(quads.signs);
            renderer.SetLandText(std::move(quads.flat));
            if (m_signs.empty())
            {
                renderer.SetLandSigns({});
            }
        }
        else if (m_geometry.labels.empty())
        {
            m_signs.clear();
            renderer.SetLandText({});
            renderer.SetLandSigns({});
        }
    }

    std::vector<TextRequest> Landscape::LabelRequests() const
    {
        std::vector<TextRequest> requests;
        requests.reserve(m_geometry.labels.size());
        for (const LandLabel& label : m_geometry.labels)
        {
            requests.push_back({label.text, 32, false, 0});
        }
        return requests;
    }

    std::string Landscape::LabelsKey() const
    {
        std::string key;
        for (const LandLabel& label : m_geometry.labels)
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
        return PickBox(m_geometry.boxes, ray);
    }
}
