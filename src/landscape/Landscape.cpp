#include "Landscape.h"

#include "Station.h"

#include <glib.h>

#include <algorithm>
#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr unsigned SmoothMs = 50;
        constexpr unsigned HeartbeatMs = 83;
        constexpr unsigned SlowMs = 250;
        // On a weak computer: how many times slower each beat is.
        constexpr unsigned LowPowerSmoothFactor = 2;
        constexpr unsigned LowPowerHeartbeatFactor = 3;
        constexpr unsigned LowPowerSlowFactor = 4;
        // The walking map: its cells, the least half-width it covers, how far past the obelisk's z it
        // reaches toward the camera, its gap from the river, and how long it is kept.
        constexpr float WalkCell = 0.5f;
        constexpr float WalkMinHalfWidth = 12.0f;
        constexpr float WalkFrontReach = 8.0f;
        constexpr float WalkRiverMargin = 0.5f;
        constexpr float WalkMapSeconds = 1.0f;
    }

    Landscape::Landscape()
        : m_random{[]() { return g_random_double(); }}
    {
        m_context.random = &m_random;
        m_context.pulses = &m_pulses;
        m_context.commands = &m_commands;
        m_context.walkers = &m_walkers;

        BuiltinParts built = MakeBuiltinParts();
        m_parts = std::move(built.parts);
        m_skyPart = built.sky;
        m_symlinks = built.symlinks;
        m_appsPart = built.apps;
        m_peersPart = built.peers;
        m_webPart = built.web;
        m_stocksPart = built.stocks;
        m_neighboursPart = built.neighbours;
        m_linksPart = built.links;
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

    void Landscape::SetShowDrop(const std::string& fingerprint, bool accepted, const std::string& hint)
    {
        if (m_peersPart->SetShowDrop(fingerprint, accepted, hint))
        {
            m_dirty = true;
        }
    }

    void Landscape::SetShowPreview(const std::string& fingerprint, const std::string& path)
    {
        if (m_peersPart->SetShowPreview(fingerprint, path))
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

    std::optional<Vec3> Landscape::IslandOf(const std::string& fingerprint) const
    {
        return m_peersPart->IslandOf(fingerprint, m_context.district);
    }

    bool Landscape::BeginIslandDrag(const std::string& fingerprint)
    {
        if (!m_peersPart->BeginIslandDrag(fingerprint, m_context.district))
        {
            return false;
        }
        m_dirty = true;
        return true;
    }

    void Landscape::MoveIslandDrag(float x, float z)
    {
        m_peersPart->MoveIslandDrag(x, z);
        m_dirty = true;
    }

    void Landscape::EndIslandDrag()
    {
        m_peersPart->EndIslandDrag();
        m_dirty = true;
    }

    bool Landscape::GrabFigure(const std::string& id)
    {
        if (!m_walkers.Grab(id))
        {
            return false;
        }
        m_dirty = true;
        return true;
    }

    void Landscape::HoldFigure(float x, float z)
    {
        m_walkers.HoldAt(x, z);
        m_dirty = true;
    }

    void Landscape::DropFigure()
    {
        m_walkers.Release();
        m_dirty = true;
    }

    void Landscape::SetHoveredWorker(const std::string& uri, float now)
    {
        m_peersPart->SetHoveredWorker(uri, now);
        m_dirty = true;
    }

    void Landscape::SetFiguresRoam(bool roam)
    {
        if (roam != m_roaming)
        {
            m_roaming = roam;
            m_dirty = true;
        }
    }

    void Landscape::SetRecall(bool recall)
    {
        if (recall != m_recall)
        {
            m_recall = recall;
            m_dirty = true;
        }
    }

    void Landscape::SetWebTerminals(bool on, std::string detail)
    {
        m_webPart->Set(on, std::move(detail));
        Refresh(m_context.now);
    }

    void Landscape::SetStocks(StockCharts charts)
    {
        if (m_stocksPart->Set(std::move(charts)))
        {
            Refresh(m_context.now);
        }
    }

    void Landscape::SetNetworkDevices(std::vector<NetworkDevice> devices)
    {
        if (m_neighboursPart->SetDevices(std::move(devices)))
        {
            Refresh(m_context.now);
        }
    }

    void Landscape::SetWifi(WifiScan scan)
    {
        // The card on the network this computer is on stands behind the pad, not on the bank.
        std::string card;
        for (const WifiNetwork& network : scan.networks)
        {
            if (network.connected)
            {
                card = network.iface;
            }
        }
        const bool moved = m_linksPart->SetDetached(card);
        if (m_neighboursPart->SetWifi(std::move(scan)) || moved)
        {
            Refresh(m_context.now);
        }
    }

    void Landscape::SetServices(const ServiceCatalog* services)
    {
        m_context.services = services;
        m_dirty = true;
    }

    void Landscape::SetCpuModel(std::shared_ptr<const ModelMesh> model)
    {
        if (model != m_context.cpuModel)
        {
            m_context.cpuModel = std::move(model);
            m_dirty = true;
        }
    }

    void Landscape::SetPeerCpuModels(std::map<std::string, std::shared_ptr<const ModelMesh>> models)
    {
        if (models != m_context.peerCpuModels)
        {
            m_context.peerCpuModels = std::move(models);
            m_dirty = true;
        }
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
            // Time alone moves only some parts; the rest are kept.
            Rebuild(now, m_dirty);
            UploadChanges(renderer);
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
                return SmoothMs * (m_lowPower ? LowPowerSmoothFactor : 1);
            case Motion::Heartbeat:
                return HeartbeatMs * (m_lowPower ? LowPowerHeartbeatFactor : 1);
            default:
                return SlowMs * (m_lowPower ? LowPowerSlowFactor : 1);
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

    void Landscape::RemakeWalkMap(float now)
    {
        // The map changes only when the buildings do: once a second is plenty.
        if (now - m_walkMapAt < WalkMapSeconds && now >= m_walkMapAt && m_walkers.Map().Valid())
        {
            return;
        }
        if (m_geometry.pads.empty() && m_geometry.blocks.empty())
        {
            return;
        }
        m_walkMapAt = now;
        const District& district = m_context.district;
        const float half = std::max(WalkMinHalfWidth, district.worldWidth / 2);
        WalkMap map(district.ox - half, district.ox + half, RiverNearEdge(district) + WalkRiverMargin, district.oz + WalkFrontReach, WalkCell);
        for (const LandPad& pad : m_geometry.pads)
        {
            map.AddSurface(pad.minX, pad.maxX, pad.minZ, pad.maxZ, pad.height);
        }
        for (const BlockInstance& block : m_geometry.blocks)
        {
            map.AddSolid(block.position[0] - block.scale[0] / 2, block.position[0] + block.scale[0] / 2, block.position[2] - block.scale[2] / 2,
                block.position[2] + block.scale[2] / 2, block.position[1], block.position[1] + block.scale[1]);
        }
        m_walkers.SetMap(std::move(map));
    }

    namespace
    {
        template <typename T>
        bool SameBytes(const std::vector<T>& a, const std::vector<T>& b)
        {
            return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
        }

        template <typename T>
        void Append(std::vector<T>& to, const std::vector<T>& from)
        {
            to.insert(to.end(), from.begin(), from.end());
        }
    }

    void Landscape::Rebuild(float now, bool full)
    {
        if (m_context.hasArea)
        {
            RemakeWalkMap(now);
        }
        if (!m_context.hasArea)
        {
            m_geometry = {};
            m_partsReady = false;
            return;
        }
        Prepare(now);
        full = full || !m_partsReady || m_partGeometry.size() != m_parts.size();
        m_partGeometry.resize(m_parts.size());
        m_walkers.Begin(now, m_roaming, m_recall);
        for (size_t i = 0; i < m_parts.size(); ++i)
        {
            LandPart& part = *m_parts[i];
            LandGeometry& slot = m_partGeometry[i];
            if (part.NeedsSnapshot() && !m_hasSnapshot)
            {
                slot = {};
                continue;
            }
            if (!full && !part.ChangesOverTime(m_context, now))
            {
                continue;
            }
            slot = {};
            part.Build(m_context, slot);
            // Each part's blocks become one range, so parts out of view are not drawn.
            MarkPart(slot, 0);
        }
        // Figures not placed by a partial rebuild may belong to a part that was not built.
        if (full)
        {
            m_walkers.End();
        }
        m_partsReady = true;
        MergeParts();
    }

    void Landscape::MergeParts()
    {
        m_geometry = {};
        for (const LandGeometry& slot : m_partGeometry)
        {
            const auto base = static_cast<uint32_t>(m_geometry.blocks.size());
            Append(m_geometry.pads, slot.pads);
            Append(m_geometry.blocks, slot.blocks);
            for (ModelDrawBatch batch : slot.models)
            {
                const auto found = std::find_if(m_geometry.models.begin(), m_geometry.models.end(),
                    [&](const ModelDrawBatch& existing) { return existing.mesh == batch.mesh; });
                if (found == m_geometry.models.end())
                {
                    m_geometry.models.push_back(std::move(batch));
                }
                else
                {
                    Append(found->instances, batch.instances);
                }
            }
            Append(m_geometry.shadows, slot.shadows);
            Append(m_geometry.glows, slot.glows);
            Append(m_geometry.flows, slot.flows);
            Append(m_geometry.labels, slot.labels);
            Append(m_geometry.icons, slot.icons);
            Append(m_geometry.screens, slot.screens);
            Append(m_geometry.boxes, slot.boxes);
            for (InstanceRange range : slot.blockRanges)
            {
                range.first += base;
                m_geometry.blockRanges.push_back(range);
            }
        }
        if (m_padBorder)
        {
            BuildPadBorder(*m_padBorder, m_context.dark, m_geometry, m_padAccent);
        }
        // The shadows and glows that blocks cast change only when the blocks do.
        if (!m_derivedValid || m_derivedDark != m_context.dark || !SameBytes(m_derivedBlocks, m_geometry.blocks) ||
            !SameBytes(m_derivedPads, m_geometry.pads))
        {
            m_blockShadows = LandShadows(m_geometry.blocks, m_geometry.pads);
            m_blockGlows = LandGlows(m_geometry.blocks, m_geometry.pads, PaletteFor(m_context.dark).glowStrength);
            m_derivedBlocks = m_geometry.blocks;
            m_derivedPads = m_geometry.pads;
            m_derivedDark = m_context.dark;
            m_derivedValid = true;
        }
        std::vector<ShadowInstance> partShadows = std::move(m_geometry.shadows);
        m_geometry.shadows = m_blockShadows;
        Append(m_geometry.shadows, partShadows);
        m_geometry.glows = m_blockGlows;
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
        m_sentBlocks = m_geometry.blocks;
        m_sentRanges = m_geometry.blockRanges;
        m_sentGlows = m_geometry.glows;
        m_sentFlows = m_geometry.flows;
        m_sentValid = true;
    }

    void Landscape::UploadChanges(GlRenderer& renderer)
    {
        if (!m_sentValid)
        {
            Upload(renderer);
            return;
        }
        if (!SameBytes(m_sentBlocks, m_geometry.blocks) || !SameBytes(m_sentRanges, m_geometry.blockRanges))
        {
            renderer.SetLandBlocks(m_geometry.blocks, m_geometry.blockRanges);
            m_sentBlocks = m_geometry.blocks;
            m_sentRanges = m_geometry.blockRanges;
        }
        // The figures move: their models and shadows go every time.
        renderer.SetLandModels(m_geometry.models);
        renderer.SetLandShadows(m_geometry.shadows);
        if (!SameBytes(m_sentGlows, m_geometry.glows))
        {
            renderer.SetGlows(m_geometry.glows);
            m_sentGlows = m_geometry.glows;
        }
        if (!SameBytes(m_sentFlows, m_geometry.flows))
        {
            renderer.SetFlows(m_geometry.flows);
            m_sentFlows = m_geometry.flows;
        }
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
