#include "Landscape.h"

#include "Station.h"

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr unsigned SmoothMs = 50;
        constexpr unsigned HeartbeatMs = 83;
        constexpr unsigned SlowMs = 250;
    }

    Landscape::Landscape()
        : m_random{[]() { return g_random_double(); }}
    {
        m_context.random = &m_random;
        m_context.pulses = &m_pulses;
        m_context.commands = &m_commands;

        BuiltinParts built = MakeBuiltinParts();
        m_parts = std::move(built.parts);
        m_skyPart = built.sky;
        m_symlinks = built.symlinks;
        m_appsPart = built.apps;
        m_peersPart = built.peers;
        m_webPart = built.web;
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
            if (m_hasSnapshot)
            {
                FitStation(m_context.district, m_snapshot);
            }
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
        FitStation(m_context.district, m_snapshot);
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
        m_redraw.Remember(m_geometry, m_sky, LabelsKey());
        m_sky = m_skyPart->Colors(m_context.dark);
        Rebuild(now);
        if (m_redraw.Differs(m_geometry, m_sky, LabelsKey()))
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

    void Landscape::SetHoveredWorker(const std::string& uri, float now)
    {
        m_peersPart->SetHoveredWorker(uri, now);
        m_dirty = true;
    }

    void Landscape::SetWebTerminals(bool on, std::string detail)
    {
        m_webPart->Set(on, std::move(detail));
        Refresh(m_context.now);
    }

    void Landscape::SetServices(const ServiceCatalog* services)
    {
        m_context.services = services;
        m_dirty = true;
    }

    void Landscape::SetWindows(std::vector<OpenWindow> windows)
    {
        m_appsPart->SetWindows(std::move(windows), g_get_real_time() / 1000);
        // Windows move and retitle all the time; most of it shows nothing here.
        Refresh(m_context.now);
    }

    void Landscape::SetPreviewed(std::set<uint64_t> previewed)
    {
        if (previewed != m_appsPart->Previewed())
        {
            m_appsPart->SetPreviewed(std::move(previewed));
            Refresh(m_context.now);
        }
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
        switch (MotionAt(now))
        {
            case Motion::Smooth:
                return SmoothMs;
            case Motion::Heartbeat:
                return HeartbeatMs;
            default:
                return SlowMs;
        }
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
        std::vector<ShadowInstance> partShadows = std::move(m_geometry.shadows);
        m_geometry.shadows = LandShadows(m_geometry.blocks, m_geometry.pads);
        m_geometry.shadows.insert(m_geometry.shadows.end(), partShadows.begin(), partShadows.end());
        m_geometry.glows = LandGlows(m_geometry.blocks, m_geometry.pads, PaletteFor(m_context.dark).glowStrength);
    }

    Vec3 Landscape::StationCenter() const
    {
        return LocalStationCenter(m_context.district);
    }

    void Landscape::Upload(GlRenderer& renderer)
    {
        renderer.SetLandBlocks(m_geometry.blocks, m_geometry.blockRanges);
        renderer.SetLandModels(m_geometry.models);
        renderer.SetLandShadows(m_geometry.shadows);
        renderer.SetGlows(m_geometry.glows);
        renderer.SetFlows(m_geometry.flows);
        m_atlas.Upload(m_geometry, renderer);
    }

    std::vector<TextRequest> Landscape::LabelRequests() const
    {
        return LandAtlas::LabelRequests(m_geometry);
    }

    std::string Landscape::LabelsKey() const
    {
        return LandAtlas::LabelsKey(m_geometry);
    }

    void Landscape::SetLabelRects(const TextImage& image, const std::string& key, GlRenderer& renderer)
    {
        m_atlas.SetLabelRects(image, key);
        Upload(renderer);
    }

    std::vector<std::string> Landscape::AppIcons() const
    {
        return LandAtlas::AppIcons(m_geometry);
    }

    std::string Landscape::IconsKey() const
    {
        return LandAtlas::IconsKey(m_geometry);
    }

    void Landscape::SetIconTiles(const ThumbImage& image, GlRenderer& renderer)
    {
        m_atlas.SetIconTiles(image, m_geometry);
        m_atlas.UploadIcons(m_geometry, renderer);
    }

    std::optional<LandPick> Landscape::Pick(const Ray& ray) const
    {
        return PickBox(m_geometry.boxes, ray);
    }
}
