#pragma once

#include "Apps.h"
#include "Circuits.h"
#include "ContainerYard.h"
#include "CommandGauges.h"
#include "CommandRunner.h"
#include "GlRenderer.h"
#include "LandParts.h"
#include "Layout.h"
#include "River.h"
#include "Sky.h"
#include "SystemMonitor.h"
#include "TextAtlas.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // A symlink in the world and the object it points at.
    struct LinkMark
    {
        float x0, z0, x1, z1;
    };

    // The live system, built around the world:
    //
    //   sky       memory in use (calm → amber → red), swap as haze, pressure darkens it
    //   obelisk   the CPU: a stepped pyramid glowing with package heat, ringed by a pillar
    //             per core, taller and hotter with load; the plinth reddens with CPU
    //             stalls, and a red dashed ring goes round it while the CPU throttles
    //   memory    a tank beside it, filled to the memory in use; a red line under it
    //             counts processes killed for memory
    //   circuits  a trace per remote host; pulses for new connections, red sparks for failures
    //   sockets   plates in front of the obelisk for listening ports, each with its number painted on,
    //             amber when other machines can reach it
    //   apps      a building per running app, as tall as its memory, hotter with CPU
    //   containers  the same for Docker and podman containers, on the other side
    //   links     a lamp post per network interface on the river bank
    //   river     download and upload lanes in a fixed channel, wider and faster with
    //             traffic, muddied by retransmissions
    //   wall      a section per disk, filled to how full it is, frames reddened by I/O
    //             stalls, saying when a filling disk will be full
    //   commands  memory and CPU gauges, a heartbeat while running, a flash on exit
    //
    // Each part is built by its own function (Obelisk, MemoryTank, Circuits, Apps, ContainerYard, River, Wall,
    // CommandGauges, Sky); this class keeps the state between samples. Values
    // step once per sample, quantized so that jitter does not redraw; only
    // water, pulses and running commands animate. Nothing moves (and no frames
    // are needed) while the system is quiet.
    class Landscape
    {
    public:
        Landscape();

        void SetTheme(bool dark);
        // The world's layout, or nullptr inside a folder, where only the sky shows.
        void SetArea(const Layout* layout);
        void SetSnapshot(const SystemSnapshot& snapshot, float now);
        void SetCommands(std::vector<CommandMark> marks, const CommandRunner& runner, float now);
        void SetLinks(std::vector<LinkMark> links);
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
        Vec3 Zenith() const { return m_sky.zenith; }
        // What the last rebuild made.
        const LandGeometry& Geometry() const { return m_geometry; }

        // Labels change rarely; rasterize them again when the key changes.
        std::vector<TextRequest> LabelRequests() const;
        std::string LabelsKey() const;
        void SetLabelRects(const TextImage& image, const std::string& key, GlRenderer& renderer);

        std::optional<LandPick> Pick(const Ray& ray) const;

    private:
        void Rebuild(float now);
        // Rebuilds and marks dirty if anything visible differs.
        void Refresh(float now);
        bool Animating(float now) const;

        bool m_dark{true};
        bool m_hasArea{};
        District m_district;
        Random m_random;

        bool m_hasSnapshot{};
        SystemSnapshot m_snapshot;
        // Quantized per sample, so jitter below a step never redraws.
        float m_mem{}, m_swap{}, m_pressure{}, m_cpu{};
        // The package's temperature in 5 °C steps.
        float m_celsius{};
        float m_cpuStall{}, m_ioStall{};
        bool m_throttling{};
        // When (landscape clock) the package last throttled.
        float m_throttledAt{-1e9f};
        // Processes killed for memory lately, and when the last was (wall clock, µs).
        int m_killed{};
        int64_t m_killedAt{};
        std::vector<float> m_cores;
        RiverLanes m_lanes{};
        std::vector<float> m_diskFill;
        std::vector<float> m_diskIo;
        // Ports and apps by place (AssignSlots), so they keep their spots.
        std::vector<std::string> m_portSlots;
        std::set<std::string> m_exposed;
        std::vector<std::string> m_appSlots;
        std::vector<LandApp> m_apps;
        std::vector<std::string> m_containerSlots;
        std::vector<LandContainer> m_containers;
        std::vector<std::string> m_linkSlots;
        std::vector<Remote> m_remotes;
        std::vector<Pulse> m_pulses;
        std::vector<LandCommand> m_commands;
        std::vector<LinkMark> m_links;

        SkyColors m_sky{};
        LandGeometry m_geometry;
        bool m_dirty{true};

        std::string m_rectsKey;
        std::vector<AtlasRect> m_rects;
        int m_atlasWidth{1}, m_atlasHeight{1};
    };
}
