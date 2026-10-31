#include "Landscape.h"

#include "parts/AppsPart.h"
#include "parts/CircuitsPart.h"
#include "parts/CommandGaugesPart.h"
#include "parts/ContainersPart.h"
#include "parts/CpuPart.h"
#include "parts/LinksPart.h"
#include "parts/MemoryPart.h"
#include "parts/RiverPart.h"
#include "parts/SocketsPart.h"
#include "parts/WallPart.h"

#include <glib.h>

#include <algorithm>
#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr unsigned SmoothMs = 33;
        constexpr unsigned HeartbeatMs = 83;
    }

    Landscape::Landscape()
        : m_random{[]() { return g_random_double(); }}
    {
        m_context.random = &m_random;
        m_context.pulses = &m_pulses;
        m_context.commands = &m_commands;

        auto sky = std::make_unique<SkyPart>();
        auto symlinks = std::make_unique<SymlinksPart>();
        m_skyPart = sky.get();
        m_symlinks = symlinks.get();
        m_parts.push_back(std::move(sky));
        m_parts.push_back(std::move(symlinks));
        // Circuits hand the remote hosts on to the command gauges.
        m_parts.push_back(std::make_unique<CircuitsPart>());
        m_parts.push_back(std::make_unique<CommandGaugesPart>());
        m_parts.push_back(std::make_unique<CpuPart>());
        // Apps say which of them lost memory before the memory tank counts kills.
        auto apps = std::make_unique<AppsPart>();
        m_appsPart = apps.get();
        m_parts.push_back(std::move(apps));
        m_parts.push_back(std::make_unique<MemoryPart>());
        m_parts.push_back(std::make_unique<SocketsPart>());
        m_parts.push_back(std::make_unique<ContainersPart>());
        // The river hands its far edge on to the wall.
        m_parts.push_back(std::make_unique<RiverPart>());
        m_parts.push_back(std::make_unique<LinksPart>());
        auto peers = std::make_unique<PeersPart>();
        m_peersPart = peers.get();
        m_parts.push_back(std::move(peers));
        m_parts.push_back(std::make_unique<WallPart>());
    }

    void Landscape::SetTheme(bool dark)
    {
        m_context.dark = dark;
        m_dirty = true;
        m_sky = m_skyPart->Colors(dark);
    }

    void Landscape::SetArea(const Layout* layout)
    {
        m_context.hasArea = layout != nullptr;
        if (layout)
        {
            m_context.district = DistrictBehind(layout->centerX, layout->centerZ, layout->width, layout->depth);
        }
        else
        {
            m_pulses.clear();
        }
        m_dirty = true;
    }

    void Landscape::SetPadBorder(std::optional<PadRect> pad)
    {
        m_padBorder = pad;
        m_dirty = true;
    }

    void Landscape::SetPadAccent(bool accent)
    {
        if (accent != m_padAccent)
        {
            m_padAccent = accent;
            m_dirty = true;
        }
    }

    void Landscape::SetDrop(const std::string& fingerprint, bool accepted, const std::string& hint)
    {
        if (m_peersPart->SetDrop(fingerprint, accepted, hint))
        {
            m_dirty = true;
        }
    }

    void Landscape::Prepare(float now)
    {
        m_context.now = now;
        m_context.wallUs = g_get_real_time();
        m_context.snapshot = m_hasSnapshot ? &m_snapshot : nullptr;
    }

    void Landscape::SetSnapshot(const SystemSnapshot& snapshot, float now)
    {
        m_context.firstSample = !m_hasSnapshot;
        m_snapshot = snapshot;
        m_hasSnapshot = true;
        Prepare(now);
        for (const auto& part : m_parts)
        {
            part->Update(m_snapshot, m_context);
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
        m_sky = m_skyPart->Colors(m_context.dark);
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
        m_symlinks->Set(std::move(links));
        m_dirty = true;
    }

    void Landscape::SetPeers(std::vector<PeerView> peers)
    {
        m_peersPart->Set(std::move(peers));
        m_dirty = true;
    }

    void Landscape::SetWindows(std::vector<OpenWindow> windows)
    {
        m_appsPart->SetWindows(std::move(windows));
        m_dirty = true;
    }

    bool Landscape::ChangesOverTime(float now) const
    {
        return std::any_of(m_parts.begin(), m_parts.end(), [&](const auto& part) { return part->ChangesOverTime(m_context, now); });
    }

    Motion Landscape::MotionAt(float now) const
    {
        Motion motion = m_context.hasArea && !m_pulses.empty() ? Motion::Smooth : Motion::None;
        for (const auto& part : m_parts)
        {
            motion = std::max(motion, part->MotionAt(m_context, now));
        }
        return motion;
    }

    bool Landscape::Step(float now, GlRenderer& renderer)
    {
        const size_t pulses = m_pulses.size();
        std::erase_if(m_pulses, [&](const Pulse& pulse) { return now > pulse.start + pulse.duration; });
        if (pulses != m_pulses.size())
        {
            m_dirty = true;
        }
        if (ChangesOverTime(now) || m_dirty)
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
        return m_context.hasArea && MotionAt(now) != Motion::None;
    }

    unsigned Landscape::FrameIntervalMs(float now) const
    {
        return MotionAt(now) == Motion::Smooth ? SmoothMs : HeartbeatMs;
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
        for (const auto& part : m_parts)
        {
            part->Rebase(seconds);
        }
        m_dirty = true;
    }

    void Landscape::Rebuild(float now)
    {
        m_geometry = {};
        if (!m_context.hasArea)
        {
            return;
        }
        Prepare(now);
        for (const auto& part : m_parts)
        {
            if (part->NeedsSnapshot() && !m_hasSnapshot)
            {
                continue;
            }
            // Each part's blocks become one range, so parts out of view are not drawn.
            const size_t first = m_geometry.blocks.size();
            part->Build(m_context, m_geometry);
            MarkPart(m_geometry, first);
        }
        if (m_padBorder)
        {
            BuildPadBorder(*m_padBorder, m_context.dark, m_geometry, m_padAccent);
        }
    }

    void Landscape::Upload(GlRenderer& renderer)
    {
        renderer.SetLandBlocks(m_geometry.blocks, m_geometry.blockRanges);
        renderer.SetFlows(m_geometry.flows);
        if (m_rectsKey == LabelsKey() && m_rects.size() == m_geometry.labels.size())
        {
            renderer.SetLandText(QuadsForLabels(m_geometry.labels, m_rects, m_atlasWidth, m_atlasHeight));
        }
        else if (m_geometry.labels.empty())
        {
            renderer.SetLandText({});
        }
        renderer.SetLandIcons(QuadsForIcons(m_geometry.icons, m_iconTiles));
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

    std::vector<std::string> Landscape::AppIcons() const
    {
        std::vector<std::string> ids;
        for (const LandIcon& icon : m_geometry.icons)
        {
            if (std::find(ids.begin(), ids.end(), icon.appId) == ids.end())
            {
                ids.push_back(icon.appId);
            }
        }
        return ids;
    }

    std::string Landscape::IconsKey() const
    {
        std::string key;
        for (const std::string& id : AppIcons())
        {
            key += id;
            key += '\n';
        }
        return key;
    }

    void Landscape::SetIconTiles(const ThumbImage& image, GlRenderer& renderer)
    {
        const std::vector<std::string> ids = AppIcons();
        m_iconTiles.clear();
        for (const ThumbImage::Tile& tile : image.tiles)
        {
            if (tile.entry >= 0 && static_cast<size_t>(tile.entry) < ids.size())
            {
                m_iconTiles[ids[static_cast<size_t>(tile.entry)]] = tile;
            }
        }
        renderer.SetLandIcons(QuadsForIcons(m_geometry.icons, m_iconTiles));
    }

    std::optional<LandPick> Landscape::Pick(const Ray& ray) const
    {
        return PickBox(m_geometry.boxes, ray);
    }
}
