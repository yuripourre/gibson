#pragma once

// What every part of the landscape builds into, and the small helpers they share.

#include "Instances.h"
#include "Signs.h"
#include "TextAtlas.h"

#include <cstdint>
#include <functional>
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
    };

    struct LandLabel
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

    // Something to hover for its hover card.
    struct LandBox
    {
        Vec3 min, max;
        LandPick pick;
    };

    struct LandGeometry
    {
        std::vector<BlockInstance> blocks;
        std::vector<FlowInstance> flows;
        std::vector<LandLabel> labels;
        std::vector<LandBox> boxes;
    };

    // Where the landscape stands: the obelisk at (ox, oz), behind the world.
    struct District
    {
        float ox{}, oz{};
        // The world's width, so the river reaches past it.
        float worldWidth{};
    };
    District DistrictBehind(float centerX, float centerZ, float width, float depth);

    // A number in [0, 1); injected so tests can fix the dice.
    using Random = std::function<double()>;

    BlockInstance Block(float x, float y, float z, float sx, float sy, float sz, Vec3 color);
    FlowInstance Flow(float x0, float z0, float x1, float z1, float width, FlowKind kind, float speed, float phase, Vec3 color, float alpha);
    Vec3 Lighten(Vec3 color, float amount);
    // Stone when idle, the trace color by half load, hot at full.
    Vec3 LoadColor(const Signals& signals, float load);

    // A stable position for a name: FNV-1a, then a fraction of it.
    uint32_t Hash(const std::string& text, uint32_t seed = 2166136261u);
    float Unit(uint32_t hash);

    // Follows `target` in whole steps, and only once it has moved a full step
    // away, so jitter around a boundary never redraws.
    void Snap(float& value, float target, float step);

    // The labels as atlas quads: flat ones on the floor, standing ones as signs
    // (laid out per view later). `rects` matches `labels`.
    struct LabelQuads
    {
        std::vector<QuadInstance> flat;
        std::vector<Sign> signs;
    };
    LabelQuads QuadsForLabels(const std::vector<LandLabel>& labels, const std::vector<AtlasRect>& rects, int atlasWidth, int atlasHeight);

    // The nearest box the ray hits.
    std::optional<LandPick> PickBox(const std::vector<LandBox>& boxes, const Ray& ray);
}
