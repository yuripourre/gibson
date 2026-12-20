#pragma once

// What every part of the landscape builds into, and the small helpers they share.

#include "Culling.h"
#include "Instances.h"
#include "passes/ModelPass.h"
#include "Layout.h"
#include "TextAtlas.h"
#include "Thumbs.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct LandPick
    {
        std::string title;
        std::string detail;
        Vec3 anchor;
        // Clicking it focuses this window (an OpenWindow id); 0 when there
        // is nothing to focus.
        uint64_t windowId{};
        // Double-clicking it goes to this place (another computer's share).
        std::string uri{};
        // When windowId is 0, clicking focuses or starts this app
        // (RunningApp::desktopId, e.g. "org.gnome.Nautilus").
        std::string appId{};
        // The walking figure this box is (FigureWalkers id): it can be picked up and dropped.
        std::string figure{};
    };

    struct LandLabel
    {
        std::string text;
        float x, z, height;
        Vec3 color;
        float alpha;
        // Centered at height `y` (on a plate or a face). Otherwise the label
        // stands on the floor at (x, z). Either way it faces the camera.
        bool upright{};
        float y{};
    };

    // An app's picture standing upright above its building, facing the camera,
    // centered at (x, y, z), `size` across at most.
    struct LandIcon
    {
        std::string appId;
        float x, y, z, size;
        // A picture found beside the process, used before the themed icon.
        std::string file{};
        // The app's desktop id, asked when `appId` (a command in a terminal) has no picture.
        std::string fallback{};
        float alpha = 1.0f;
        // Used when `silhouette` is set: the mark is drawn in this color.
        Vec3 color{1, 1, 1};
        bool silhouette{};
        // Lying flat instead of facing the camera: `axisU` (right) and `axisV`
        // (up on the picture) are unit directions in the world.
        bool flat{};
        Vec3 axisU{1, 0, 0};
        Vec3 axisV{0, 1, 0};
        // When both are set, the picture fits inside this rectangle. Otherwise
        // `size` is the longer side.
        float fitWidth{};
        float fitHeight{};
    };

    // Where a window's live picture stands: its bottom edge centered at
    // (x, y, z), ScreenSize across at most, facing the camera.
    inline constexpr float ScreenSize = 0.8f;
    struct LandScreen
    {
        uint64_t windowId{};
        float x{}, y{}, z{};
        // Its window's place in the desktop's window list: 0 was used last.
        size_t recency{};
    };

    // Something to hover for its hover card.
    struct LandBox
    {
        Vec3 min, max;
        LandPick pick;
    };

    // A slab things stand on: what stands on it shades and lights its top.
    struct LandPad
    {
        float minX{}, maxX{}, minZ{}, maxZ{};
        float height{};
    };

    struct LandGeometry
    {
        std::vector<LandPad> pads;
        std::vector<BlockInstance> blocks;
        // Meshes standing on the land (the worker figures), instanced by mesh.
        std::vector<ModelDrawBatch> models;
        // Derived from `blocks` (LandShadows), so they redraw when the blocks do;
        // parts add the ones of what is not a block (the models).
        std::vector<ShadowInstance> shadows;
        // Likewise (LandGlows).
        std::vector<GlowInstance> glows;
        std::vector<FlowInstance> flows;
        std::vector<LandLabel> labels;
        std::vector<LandIcon> icons;
        std::vector<LandScreen> screens;
        std::vector<LandBox> boxes;
        // A box per part around its blocks, for culling (MarkPart).
        std::vector<InstanceRange> blockRanges;
    };

    // Where the landscape stands: the obelisk at (ox, oz), behind the world.
    // The narrowest this machine's pad gets: room for a full row of port plates.
    inline constexpr float StationMinHalfWidth = 5.0f;
    // How many columns the apps' block can have, and how many it has at most.
    inline constexpr size_t MaxAppColumns = 6;

    struct District
    {
        float ox{}, oz{};
        // The world's width, so the river reaches past it.
        float worldWidth{};
        // How far this machine's pad reaches each side of its center (FitStation).
        float padLeft{StationMinHalfWidth}, padRight{StationMinHalfWidth};
        // The columns the apps' block has now, so its wires leave right past it.
        size_t appColumns{MaxAppColumns};
    };
    District DistrictBehind(float centerX, float centerZ, float width, float depth);

    // A number in [0, 1); injected so tests can fix the dice.
    using Random = std::function<double()>;

    BlockInstance Block(float x, float y, float z, float sx, float sy, float sz, Vec3 color);
    // Adds `instance` of `mesh` to `out`, in the batch of that mesh.
    void AddModelInstance(LandGeometry& out, const std::shared_ptr<const ModelMesh>& mesh, const ModelInstance& instance);
    FlowInstance Flow(float x0, float z0, float x1, float z1, float width, FlowKind kind, float speed, float phase, Vec3 color, float alpha);
    // A line through `points` (x, z on the floor), one strip per leg. At each
    // turn the leg in runs on half the width and the leg out starts half the
    // width on, so they meet edge to edge: no notch outside the corner, and no
    // piece drawn twice inside it (lights add up, so that would show).
    void AddPolyline(LandGeometry& out, const std::vector<Vec3>& points, float width, FlowKind kind, Vec3 color, float alpha);
    // A soft shadow for each block standing on the floor, thrown away from the
    // sun. Flat plates, thin posts and whatever stands on another block get none.
    std::vector<ShadowInstance> LandShadows(const std::vector<BlockInstance>& blocks, const std::vector<LandPad>& pads = {});
    // The block shining by its own light: 0 is lit by the sun alone, 1 only by itself.
    BlockInstance Lit(BlockInstance block, float emissive);
    // Light on the floor around each block that shines, in its color.
    std::vector<GlowInstance> LandGlows(const std::vector<BlockInstance>& blocks, const std::vector<LandPad>& pads = {}, float strength = 0.16f);
    Vec3 Lighten(Vec3 color, float amount);
    // Stone when idle, the trace color by half load, hot at full.
    Vec3 LoadColor(const Signals& signals, float load);
    // How far stalls (a PSI share, 0..100) push Pressure(): calm with none,
    // amber around 10%, red from 20%.
    float StallLevel(double percent);

    // A stable position for a name: FNV-1a, then a fraction of it.
    uint32_t Hash(const std::string& text, uint32_t seed = 2166136261u);
    float Unit(uint32_t hash);

    // Follows `target` in whole steps, and only once it has moved a full step
    // away, so jitter around a boundary never redraws.
    void Snap(float& value, float target, float step);

    // `name` cut to 13 characters with an ellipsis, for a label under a small block.
    std::string ShortLabel(const std::string& name);

    // `title` without the symbols in front of it. Programs animate a spinner
    // there ("◐ Building"), which would otherwise redraw the labels every tick.
    // ASCII stays: "~/src" and "* build" mean something.
    std::string WithoutLeadingSymbols(const std::string& title);

    // Closes a part: the blocks added since `firstBlock` become one range.
    void MarkPart(LandGeometry& out, size_t firstBlock);

    // Fills `slots` with `names`: a name already in a slot keeps it, slots of
    // names no longer present free up, and new names take the first free
    // ones in the order given, up to `max` slots. Empty strings are free slots.
    void AssignSlots(std::vector<std::string>& slots, const std::vector<std::string>& names, size_t max);

    // The labels as camera-facing atlas quads. `rects` matches `labels`.
    std::vector<QuadInstance> QuadsForLabels(const std::vector<LandLabel>& labels, const std::vector<AtlasRect>& rects, int atlasWidth, int atlasHeight);

    // The icons as atlas quads; `tiles` holds each app's picture by its id.
    // Apps without a tile show nothing.
    std::vector<QuadInstance> QuadsForIcons(const std::vector<LandIcon>& icons, const std::map<std::string, ThumbImage::Tile>& tiles);

    // The picture of `screen`, `aspect` (width over height) wide.
    QuadInstance QuadForScreen(const LandScreen& screen, float aspect);

    // The nearest box the ray hits.
    std::optional<LandPick> PickBox(const std::vector<LandBox>& boxes, const Ray& ray);

    // A thin rim around the folder pad (not pickable); bright and thicker when
    // it is where a drag of files would land.
    void BuildPadBorder(const PadRect& pad, bool dark, LandGeometry& out, bool accent = false);
}
