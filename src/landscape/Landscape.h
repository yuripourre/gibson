#pragma once

#include "Circuits.h"
#include "FigureWalk.h"
#include "CommandGauges.h"
#include "CommandRunner.h"
#include "GlRenderer.h"
#include "LandParts.h"
#include "Layout.h"
#include "River.h"
#include "Sky.h"
#include "LandAtlas.h"
#include "RedrawTracker.h"
#include "parts/BuiltinParts.h"
#include "parts/LandPart.h"
#include "SystemMonitor.h"
#include "TextAtlas.h"

#include <map>
#include <memory>
#include <set>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // The live system, built around the world:
    //
    //   sky       memory in use (calm → amber → red), swap as haze, pressure darkens it
    //   obelisk   the CPU: a stepped pyramid glowing with package heat, ringed by a pillar
    //             per core, taller and hotter with load; the plinth reddens with CPU
    //             stalls
    //   memory    a tank beside it, filled to the memory in use; a red line under it
    //             counts processes killed for memory
    //   circuits  a trace per remote host; pulses for new connections, red sparks for failures
    //   sockets   plates in front of the obelisk for listening ports, each with its number painted on,
    //             amber when other machines can reach it
    //   apps      a building per running app, as tall as its memory, hotter with CPU
    //   containers  the same for Docker and podman containers, on the other side
    //   services   a little robot per system service, in rows in front of this computer, the lamp on its helmet showing the status
    //   links     a lamp post per network interface on the river bank
    //   doors     a door per other computer running Gibson (and this one), lit when
    //             it is on, with its CPU, memory and disk as gauges behind it
    //   river     download and upload lanes in a fixed channel, wider and faster with
    //             traffic, muddied by retransmissions
    //   wall      in front of the river, a section per disk, filled to how full it is, frames reddened by I/O
    //             stalls
    //   commands  memory and CPU gauges, a heartbeat while running, a flash on exit
    //   stocks    an island past the far bank: S&P 500 and MSFT candles, off until asked
    //   devices   a block per device on the local network on the near bank, left of the
    //             lamp posts, the router first; off until asked
    //   wifi      a mast per Wi-Fi network in range at the near bank's water edge, as tall
    //             as its signal, the one this computer is on lit green, with a stone antenna
    //             for the band and a bead for the channel (fixed height per channel, blue at
    //             2.4 GHz, gold at 5 and 6), and a bus to it from this pad and the devices on
    //             it; off until asked
    //
    // Each part is a LandPart under parts/ (SkyPart, CpuPart, MemoryPart,
    // CircuitsPart, AppsPart, ...), drawing with the builders beside this
    // file (Obelisk, River, ...); this class keeps them in order (from
    // MakeBuiltinParts), shares a LandContext between them, and decides when
    // to redraw (with a RedrawTracker). A LandAtlas holds the label and icon
    // pictures. Values step once
    // per sample, quantized so that jitter does not redraw; only water,
    // pulses and running commands animate. Nothing moves (and no frames are
    // needed) while the system is quiet.
    class Landscape
    {
    public:
        Landscape();
        Landscape(const Landscape&) = delete;
        Landscape& operator=(const Landscape&) = delete;

        void SetTheme(bool dark);
        // The world's layout, or nullptr when only the sky shows.
        void SetArea(const Layout* layout);
        // A thin border around the folder pad on the floor.
        void SetPadBorder(std::optional<PadRect> pad);
        // Files are being dragged over another computer's room: light up its pad.
        void SetPadAccent(bool accent);
        // Files are being dragged over a door (empty fingerprint: none).
        void SetDrop(const std::string& fingerprint, bool accepted, const std::string& hint);
        // A picture or a video is being dragged over a computer's screen.
        void SetShowDrop(const std::string& fingerprint, bool accepted, const std::string& hint);
        // A still of what that screen is showing. Empty `path` clears it.
        void SetShowPreview(const std::string& fingerprint, const std::string& path);
        void SetSnapshot(const SystemSnapshot& snapshot, float now);
        void SetCommands(std::vector<CommandMark> marks, const CommandRunner& runner, float now);
        void SetLinks(std::vector<LinkMark> links);
        // The computers running Gibson, for the doors.
        void SetPeers(std::vector<PeerView> peers);
        // Where that computer's island stands (null when it has none).
        std::optional<Vec3> IslandOf(const std::string& fingerprint) const;
        // Dragging an island across the floor; End clears the drag hold.
        bool BeginIslandDrag(const std::string& fingerprint);
        void MoveIslandDrag(float x, float z);
        void EndIslandDrag();
        // Picking a walking service or worker figure up (it hangs in the air, following (x, z)) and dropping it (it falls).
        bool GrabFigure(const std::string& id);
        void HoldFigure(float x, float z);
        void DropFigure();
        bool CanGrabFigure(const std::string& id) const { return m_walkers.CanGrab(id); }
        // The pointer is over this worker figure (gibson-worker:// uri), or none: it comes out of its hat.
        void SetHoveredWorker(const std::string& uri, float now);
        // Services and workers wander the scene, or all stand at home.
        void SetFiguresRoam(bool roam);
        // A weak computer: animation beats at a fraction of the pace.
        void SetLowPower(bool lowPower)
        {
            m_lowPower = lowPower;
            m_context.lowPower = lowPower;
            m_dirty = true;
        }
        // Every figure runs home while this holds (Ctrl).
        void SetRecall(bool recall);
        // The services recognised by port, shown on the plates; must outlive the landscape.
        void SetServices(const ServiceCatalog* services);
        // The model on this computer's CPU prism; null for a plain one.
        void SetCpuModel(std::shared_ptr<const ModelMesh> model);
        // The model each other computer chose for its prism, by fingerprint.
        void SetPeerCpuModels(std::map<std::string, std::shared_ptr<const ModelMesh>> models);
        // The beacon of browser terminals on this computer's pad; `detail` is what hovering it says.
        void SetWebTerminals(bool on, std::string detail);
        // S&P 500 and MSFT candles for the island past the river. Empty draws nothing.
        void SetStocks(StockCharts charts);
        // The devices on the local network, for the near bank; empty draws nothing.
        void SetNetworkDevices(std::vector<NetworkDevice> devices);
        // The Wi-Fi networks in range, at the water's edge; empty draws nothing.
        void SetWifi(WifiScan scan);
        // The desktop's open windows, for the apps' buildings.
        void SetWindows(std::vector<OpenWindow> windows);
        // The windows whose live picture is showing.
        void SetPreviewed(std::set<uint64_t> previewed);
        // Adds a part after the built-in ones (a new signal, or a test's).
        void AddPart(std::unique_ptr<LandPart> part) { m_parts.push_back(std::move(part)); }
        // Where pulses pick their hosts and sparks their angles (tests fix it).
        void SetRandom(Random random) { m_random = std::move(random); }

        // Advances animation, uploading what changed. Returns whether it
        // needs another frame.
        bool Step(float now, GlRenderer& renderer);
        bool NeedsFrames(float now) const;
        // How often to draw while animating: smooth for water and pulses,
        // slower when only a command's heartbeat moves.
        unsigned FrameIntervalMs(float now) const;
        // The caller's clock moved back by `seconds`; shift times kept on it.
        void Rebase(float seconds);
        // Pushes everything (after a context loss or a theme change).
        void Upload(GlRenderer& renderer);

        Vec3 Horizon() const { return m_sky.horizon; }
        // Where this computer's station stands (for development views).
        Vec3 StationCenter() const;
        Vec3 Zenith() const { return m_sky.zenith; }
        // What the last rebuild made.
        const LandGeometry& Geometry() const { return m_geometry; }

        // Labels change rarely; rasterize them again when the key changes.
        std::vector<TextRequest> LabelRequests() const;
        std::string LabelsKey() const;
        void SetLabelRects(const TextImage& image, const std::string& key, GlRenderer& renderer);

        // The apps whose icons the buildings show, once each, and a key that
        // changes with them. Tiles for them (entry = position in AppIcons())
        // come back from the thumbnail loader.
        std::vector<std::string> AppIcons() const;
        std::string IconsKey() const;
        void SetIconTiles(const ThumbImage& image, GlRenderer& renderer);

        std::optional<LandPick> Pick(const Ray& ray) const;

    private:
        // `full` builds every part; otherwise only those that change with time are built again and the rest
        // are taken as they were.
        void Rebuild(float now, bool full = true);
        // Puts what the parts made, in order, into m_geometry, with what is derived from all of it.
        void MergeParts();
        // Sends to the renderer what differs from the last upload.
        void UploadChanges(GlRenderer& renderer);
        // Where figures may walk, from what the last rebuild made.
        void RemakeWalkMap(float now);
        // Rebuilds and marks dirty if anything visible differs.
        void Refresh(float now);
        // Points the context at this sample's time.
        void Prepare(float now);
        bool ChangesOverTime(float now) const;
        Motion MotionAt(float now) const;

        Random m_random;
        bool m_hasSnapshot{};
        SystemSnapshot m_snapshot;
        std::vector<Pulse> m_pulses;
        std::vector<LandCommand> m_commands;
        LandContext m_context;
        FigureWalkers m_walkers;
        bool m_roaming{true};
        bool m_lowPower{false};
        bool m_recall{};
        // When the map of where figures may walk was last made (landscape clock).
        float m_walkMapAt{-1000};

        // In order: each may use what earlier ones left in the context.
        std::vector<std::unique_ptr<LandPart>> m_parts;
        SkyPart* m_skyPart{};
        SymlinksPart* m_symlinks{};
        AppsPart* m_appsPart{};
        PeersPart* m_peersPart{};
        WebPart* m_webPart{};
        StocksPart* m_stocksPart{};
        NeighboursPart* m_neighboursPart{};
        LinksPart* m_linksPart{};

        SkyColors m_sky{};
        LandGeometry m_geometry;
        // What each part built last, so a frame that moves only the figures builds only theirs.
        std::vector<LandGeometry> m_partGeometry;
        bool m_partsReady{};
        // What was last uploaded of the parts of the geometry that rarely change.
        std::vector<BlockInstance> m_sentBlocks;
        std::vector<InstanceRange> m_sentRanges;
        std::vector<GlowInstance> m_sentGlows;
        std::vector<FlowInstance> m_sentFlows;
        bool m_sentValid{};
        // The blocks and pads the derived shadows and glows were made from, and those.
        std::vector<BlockInstance> m_derivedBlocks;
        std::vector<LandPad> m_derivedPads;
        std::vector<ShadowInstance> m_blockShadows;
        std::vector<GlowInstance> m_blockGlows;
        bool m_derivedDark{};
        bool m_derivedValid{};
        bool m_dirty{true};

        RedrawTracker m_redraw;
        LandAtlas m_atlas;
        std::optional<PadRect> m_padBorder;
        bool m_padAccent{};
    };
}
