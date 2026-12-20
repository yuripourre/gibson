#pragma once

// Services and workers wandering the scene. Each figure has a home (where it
// stands when still); while roaming it picks a free spot of the ground or a
// pad, walks there, rests a moment and picks another. While "recall" is on
// (Ctrl held) every figure runs straight back home. A WalkMap says where
// figures may go; FigureWalkers keeps each figure's walk from one rebuild to
// the next.

#include "LandParts.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // Where a figure is, and which way it faces (0: toward +z; the facing
    // direction is (sin yaw, cos yaw)).
    struct FigurePose
    {
        float x{}, y{}, z{};
        float yaw{};
        bool walking{};
        // How far it is held above the floor it stands over (picked up, or still falling).
        float lift{};
    };

    // A rectangle of the floor a figure keeps to while it wanders (a worker, its pad); `set` false: anywhere.
    struct FigureBounds
    {
        float minX{}, maxX{}, minZ{}, maxZ{};
        bool set{};
    };

    // Asks where the figure `id` stands now, given its home. `mobile` is false for a
    // figure that stays put (a helmet lying on the floor).
    using FigurePlacer = std::function<FigurePose(const std::string& id, float homeX, float homeY, float homeZ, bool mobile, const FigureBounds& bounds)>;

    // How high a picked-up figure hangs over the floor.
    inline constexpr float HoldHeight = 0.9f;

    // How far a walking figure's bob lifts it, as a fraction of its height, and how fast it bobs.
    inline constexpr float WalkBobHeight = 0.05f;
    float WalkBob(float now, float height);

    // What can be walked on: a grid over a rectangle of the floor, each cell
    // with the height of its surface, or blocked.
    class WalkMap
    {
    public:
        // Cells are `cell` across, over [minX, maxX] x [minZ, maxZ].
        WalkMap() = default;
        WalkMap(float minX, float maxX, float minZ, float maxZ, float cell);

        // Whether anything is known: an empty map lets nobody go anywhere.
        bool Valid() const { return !m_height.empty(); }
        float MinX() const { return m_minX; }
        float MaxX() const { return m_maxX; }
        float MinZ() const { return m_minZ; }
        float MaxZ() const { return m_maxZ; }

        // A slab of the floor at `height` that may be walked on.
        void AddSurface(float minX, float maxX, float minZ, float maxZ, float height);
        // Something solid from `y0` to `y1` over the box: blocks the cells whose surface it stands on and rises above.
        // Call after every surface is added.
        void AddSolid(float minX, float maxX, float minZ, float maxZ, float y0, float y1);

        // Whether (x, z) is inside and not blocked, and its surface's height.
        bool Free(float x, float z) const;
        float HeightAt(float x, float z) const;
        // Whether a straight walk is free, but for the first `skip` of it (a figure's own spot).
        bool SegmentFree(float x0, float z0, float x1, float z1, float skip = 0) const;

    private:
        int Index(float x, float z) const;

        float m_minX{}, m_maxX{}, m_minZ{}, m_maxZ{}, m_cell{1};
        int m_cols{}, m_rows{};
        std::vector<float> m_height;
        std::vector<char> m_blocked;
    };

    class FigureWalkers
    {
    public:
        // `random` gives numbers in [0, 1); the default is a fixed sequence.
        explicit FigureWalkers(Random random = {});

        void SetMap(WalkMap map) { m_map = std::move(map); }
        const WalkMap& Map() const { return m_map; }

        // Starts a rebuild at `now`: figures move by the time since the last one (at most a tenth of a second).
        // `roaming` off puts them all home; `recall` makes them run there.
        void Begin(float now, bool roaming, bool recall);
        // Ends it: figures not placed since Begin are forgotten.
        void End();

        FigurePose Place(const std::string& id, float homeX, float homeY, float homeZ, bool mobile, const FigureBounds& bounds = {});
        FigurePlacer Placer();

        bool Roaming() const { return m_roaming; }
        // Whether the last rebuild had any figure that wanders (and so needs frames while roaming).
        bool AnyMobile() const { return m_mobile > 0; }
        // Whether any figure is away from home (so it must be drawn again to bring it back).
        bool AnyAway() const { return m_away > 0; }

        // Picking a figure up: it rises off the floor and follows (x, z) as if suspended; letting go
        // drops it, and it falls to the floor there and goes on roaming. Only a figure that is
        // walking about can be picked up.
        bool Grab(const std::string& id);
        void HoldAt(float x, float z);
        void Release();
        bool Holding() const { return !m_heldId.empty(); }
        bool CanGrab(const std::string& id) const;

    private:
        struct State
        {
            float x{}, y{}, z{}, yaw{};
            float targetX{}, targetZ{};
            bool hasTarget{};
            float pause{};
            bool walking{};
            bool away{};
            bool initialized{};
            // Walking about as of the last pass, so it may be picked up.
            bool grabbable{};
            bool held{};
            bool falling{};
            float lift{};
            float fallSpeed{};
            // The floor it stands over, and where it will land.
            float surface{};
            float landX{}, landZ{};
            float homeX{}, homeZ{};
            uint64_t stamp{};
            FigurePose pose;
        };

        void PickTarget(State& state, const FigureBounds& bounds);
        float GroundAt(const State& state, float x, float z) const;
        float Rand() { return static_cast<float>(m_random()); }

        Random m_random;
        WalkMap m_map;
        std::map<std::string, State> m_states;
        float m_last{};
        bool m_started{};
        float m_dt{};
        bool m_roaming{true};
        bool m_recall{};
        std::string m_heldId;
        float m_holdX{}, m_holdZ{};
        uint64_t m_pass{};
        size_t m_mobile{};
        size_t m_away{};
        size_t m_mobileNow{};
        size_t m_awayNow{};
    };
}
