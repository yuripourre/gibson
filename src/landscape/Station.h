#pragma once

#include "LandParts.h"
#include "SystemMonitor.h"
#include "Theme.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    // The shapes of a computer, shared by this machine's district and the
    // islands of the others, so both look alike.

    // The CPU's stepped pyramid: its base is `PyramidBaseWidth` wide and it
    // rises `PyramidTiers * PyramidTierHeight`, both times `scale`.
    constexpr int PyramidTiers = 4;
    constexpr float PyramidBaseWidth = 1.15f;
    constexpr float PyramidTierHeight = 0.42f;

    // Layout and size for a station pad (local full size, remote island scale).
    // The local pad gives each tank its own column clear of the core pillars;
    // an island has no pillars and only a few tanks, so it packs them closer.
    struct StationScale
    {
        float size{};
        float padWidth{};
        float padDepth{};
        float padHeight{};
        float padLighten{};
        // Where CPU, memory and disks sit on the pad (offsets from pad center).
        float pieceZ{};
        // Where the tanks (memory, swap, video, disks) stand from the pad's center, toward the back
        // of where the CPU stands.
        float tankZ{};
        float memoryX{};
        float videoX{};
        float swapGapX{};
        float diskX{};
        float diskStep{};
        float tankWidth{};
        float tankHeight{};
        float tankDepth{};
        float tankInset{};
        float memoryPressureFloor{};
        float memoryPressureSpan{};
        size_t maxDisks{};
    };

    StationScale LocalScale();
    StationScale IslandScale();

    // Gap from the river's near bank to the back edge of a peer island pad.
    float PeerIslandBackGap();

    // Where this machine's station pad is centered.
    Vec3 LocalStationCenter(const District& district);

    // Sizes the pad to what stands on it, from the tanks this machine has.
    void FitStation(District& district, const SystemSnapshot& snapshot);

    // Where the local video tank of GPU `gpu` (0: the biggest) stands from the
    // pad's center: past the swap tank when there is one, else in its place,
    // and each next GPU's a column further out.
    float LocalVideoX(bool hasSwap, size_t gpu = 0);

    // GPUs a peer's island shows tanks for (it has room for two beside its memory).
    inline constexpr size_t MaxIslandGpus = 2;

    // A GPU tank's name: the card's ("Radeon AI PRO R9700"), with "(1)", "(2)"
    // when two cards share it; "Video" (or "Video 1", "Video 2"...) for one with none.
    std::string VideoTitle(const std::vector<VideoMemory>& gpus, size_t gpu);
    // A GPU tank's hover text: "1.2 GB of 16 GB", or for an integrated GPU with
    // no VRAM "325 MB of 16 GB shared memory (half the RAM)".
    std::string VideoDetail(const VideoMemory& gpu);

    // A disk's name on the floor: the last part of its path, kept short.
    std::string DiskLabelName(const std::string& path);

    // The tanks' labels: height, and gap from the tank's front to the label's center.
    // The metal cap on top of a tank; anything drawn on it stands on its top.
    inline constexpr float TankCap = 0.06f;
    inline constexpr float TankLabelHeight = 0.2f;
    inline constexpr float TankLabelGap = 0.4f;

    // A floor label standing on the pad, where the floor's height would sink it.
    LandLabel PadLabel(std::string text, float x, float z, float height, Vec3 color, float alpha = 1);

    // Where a peer island pad is centered.
    Vec3 IslandCenter(const District& district, size_t slot, size_t maxSlots);

    // The z of a pad's front edge (door side, toward the camera).
    float StationFrontEdge(Vec3 padCenter, float padDepth);

    // Stands the pyramid on `baseY` at (x, z), each tier a little lighter than
    // the one below so the steps read. Returns the height of its top.
    float BuildPyramid(float x, float baseY, float z, float scale, Vec3 glow, LandGeometry& out, float emissive = 0);

    // A frame with a fill in front of it, like a wall section: `fill` (0..1)
    // of the height, `inset` narrower than the frame.
    void BuildTank(Vec3 at, float width, float height, float depth, float inset, float fill, Vec3 frame, Vec3 color, LandGeometry& out);

    // A disk's fill: the trace color, warming past 70% full, lit by `io`.
    Vec3 DiskColor(const Signals& signals, float fill, float io);

    Vec3 VideoFillColor(const Signals& signals, float fill);

    // A pad's base, which shows as its rim around the deck: its color, and how
    // much it shines by its own light.
    struct PadRim
    {
        Vec3 color;
        float glow{};
    };

    // A lit pad's rim is a band of the trace color's light, turning through
    // `up` to `hot` with `strain` (0..1); a computer that is away keeps a dim one.
    PadRim PadRimFor(const Signals& signals, bool lit, float strain = 0);

    void BuildStationPad(float x, float z, const StationScale& scale, PadRim rim, LandGeometry& out);
    // The deck on top of a pad, inset so the rim shows around it; flush with
    // the pad's top, so what stands there meets it.
    void BuildPadDeck(float x, float z, float width, float depth, const StationScale& scale, const Signals& signals, LandGeometry& out);

    struct StationDisk
    {
        std::string label;
        float fill{};
        float io{};
        std::string hoverTitle;
        std::string hoverDetail;
        Vec3 pickAnchor{};
        Vec3 labelColor{};
        float labelAlpha{1};
    };

    // Tanks in a row along +x from the first center; shared by local and peer stations.
    void BuildStationDisks(float rowX, float rowZ, float baseY, const StationScale& scale, Vec3 frame, const Signals& signals,
        const std::vector<StationDisk>& disks, LandGeometry& out, const std::string& target = {});

    // The model a computer chose for its CPU prism, standing on the apex at
    // (x, apexY, z): no taller than PrismModelHeight and no wider than
    // PrismModelWidth (times `size`, the station's scale), facing the front,
    // dimmed while the computer is not `lit`. Returns its top (`apexY` without one).
    inline constexpr float PrismModelHeight = 0.7f;
    inline constexpr float PrismModelWidth = 0.6f;
    float AddPrismModel(LandGeometry& out, const std::shared_ptr<const ModelMesh>& model, float x, float apexY, float z, float size, bool lit);

    // CPU + memory (+ swap when `swapFill` >= 0) on a pad at (x, z), with
    // `prismModel` (if any) on top of the CPU prism. Returns the prism's apex.
    float BuildStationCore(float x, float z, const StationScale& scale, bool lit, PadRim pad, float cpuLoad, float memoryFill, float swapFill,
        const Signals& signals, LandGeometry& out, std::vector<LandBox>* boxes = nullptr, const std::string& namePrefix = {},
        const std::string& target = {}, const std::string& cpuDetail = {}, const std::string& memoryDetail = {},
        const std::string& swapDetail = {}, const std::shared_ptr<const ModelMesh>& prismModel = nullptr);

    // The video tank of GPU `gpu` (0: the biggest), each next one a column
    // further out (diskStep); `title` heads its hover card after the name.
    void BuildStationVideo(float x, float z, const StationScale& scale, bool lit, float vramFill, const Signals& signals, LandGeometry& out,
        std::vector<LandBox>* boxes = nullptr, const std::string& namePrefix = {}, const std::string& target = {}, const std::string& detail = {},
        size_t gpu = 0, const std::string& title = "Video");
}
