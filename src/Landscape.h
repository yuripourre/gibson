#pragma once

#include "CommandRunner.h"
#include "GlRenderer.h"
#include "Layout.h"
#include "Signs.h"
#include "SystemMonitor.h"
#include "TextAtlas.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Where a command object stands, for its gauges and status line.
    struct CommandMark
    {
        std::string id;
        float x, z;
    };

    // A symlink in the world and the object it points at.
    struct LinkMark
    {
        float x0, z0, x1, z1;
    };

    struct LandPick
    {
        std::string title;
        std::string detail;
        Vec3 anchor;
    };

    // The live system, built around the world:
    //
    //   sky       memory in use (calm → amber → red), swap as haze, pressure darkens it
    //   obelisk   one ring per CPU core, wider and hotter with load
    //   circuits  a trace per remote host; pulses for new connections, red sparks for failures
    //   sockets   small pylons around the obelisk for listening ports, each with its number on a sign
    //   river     download and upload lanes, wider and faster with traffic
    //   wall      a section per disk, filled to how full it is
    //   commands  memory and CPU gauges, a heartbeat while running, a flash on exit
    //
    // Values step once per sample, quantized so that jitter does not redraw;
    // only water, pulses and running commands animate. Nothing moves (and no
    // frames are needed) while the system is quiet.
    class Landscape
    {
    public:
        void SetTheme(bool dark);
        // The world's layout, or nullptr inside a folder, where only the sky shows.
        void SetArea(const Layout* layout);
        void SetSnapshot(const SystemSnapshot& snapshot, float now);
        void SetCommands(std::vector<CommandMark> marks, const CommandRunner& runner, float now);
        void SetLinks(std::vector<LinkMark> links);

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

        Vec3 Horizon() const { return m_horizon; }
        Vec3 Zenith() const { return m_zenith; }

        // Labels change rarely; rasterize them again when the key changes.
        std::vector<TextRequest> LabelRequests() const;
        std::string LabelsKey() const;
        void SetLabelRects(const TextImage& image, const std::string& key, GlRenderer& renderer);
        // Standing labels, laid out per view (LayoutSigns) in the land atlas.
        const std::vector<Sign>& Signs() const { return m_signs; }

        std::optional<LandPick> Pick(const Ray& ray) const;

    private:
        struct Remote
        {
            std::string address;
            int count{};
            int established{};
            bool incoming{};
            std::vector<int> ports;
            std::vector<std::string> commands;
        };

        struct Pulse
        {
            float x0, z0, x1, z1;
            float start, duration;
            Vec3 color;
            float width;
        };

        struct Label
        {
            std::string text;
            float x, z, height;
            Vec3 color;
            float alpha;
            // A sign standing at height `y` and turned to the camera, rather
            // than text lying on the floor.
            bool standing{};
            float y{};
        };

        struct Box
        {
            Vec3 min, max;
            LandPick pick;
        };

        struct Command
        {
            CommandMark mark;
            CommandState state;
            // Gauge heights.
            float memory{}, cpu{};
            // When (on our clock) it last stopped, for the exit flash.
            float stoppedAt{-1e9f};
            int connections{};
        };

        void Rebuild(float now);
        // Rebuilds and marks dirty if anything visible differs.
        void Refresh(float now);
        Vec3 NodePosition(const std::string& address) const;
        // A trace from the obelisk to a node: out of its back, then across.
        void Route(Vec3 node, float& sx, float& sz, float& cx, float& cz) const;
        void AddPulse(float x0, float z0, float x1, float z1, float start, Vec3 color, float width);
        void AddRoutePulse(Vec3 node, bool outward, float start, Vec3 color);
        void UpdateSky();

        bool m_dark{true};
        bool m_hasArea{};
        float m_cx{}, m_cz{}, m_width{}, m_depth{};

        bool m_hasSnapshot{};
        SystemSnapshot m_snapshot;
        // Quantized per sample, so jitter below a step never redraws.
        float m_mem{}, m_swap{}, m_pressure{}, m_cpu{};
        std::vector<float> m_cores;
        float m_rxWidth{}, m_txWidth{};
        float m_rxSpeed{}, m_txSpeed{};
        std::vector<float> m_diskFill;
        std::vector<float> m_diskIo;
        std::vector<Remote> m_remotes;
        std::vector<Pulse> m_pulses;
        std::vector<Command> m_commands;
        std::vector<LinkMark> m_links;

        Vec3 m_horizon{}, m_zenith{};
        Vec3 m_skyHorizon{}, m_skyZenith{};

        std::vector<BlockInstance> m_blocks;
        std::vector<FlowInstance> m_flows;
        std::vector<Label> m_labels;
        std::vector<Sign> m_signs;
        std::vector<Box> m_boxes;
        bool m_dirty{true};

        std::string m_rectsKey;
        std::vector<AtlasRect> m_rects;
        int m_atlasWidth{1}, m_atlasHeight{1};
    };
}
