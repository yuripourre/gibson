#pragma once

#include "Layout.h"
#include "camera/Flight.h"
#include "camera/Glide.h"
#include "camera/OrbitInertia.h"
#include "camera/Poses.h"
#include "VecMath.h"

#include <functional>
#include <optional>
#include <vector>

namespace Gibson
{
    // Every item of a layout, as something to walk around.
    std::vector<Obstacle> ObstaclesFor(const Layout& layout);

    // Orbit camera looking down at the grid: left drag orbits, middle drag (or
    // Shift+wheel, forward and back) pans, the wheel zooms, all with inertia.
    // `alpha` is the angle around Y (π/2 puts the camera on +z), `beta` the
    // angle from straight up.
    //
    // Held keys glide it (forward/strafe along the floor, turn around the
    // target), and walk mode swaps it for an eye-level camera, blending
    // smoothly between the two. The motion is done by the parts under
    // camera/: OrbitInertia, Glide, Flight and the walker's helpers.
    class Camera
    {
    public:
        static constexpr float EyeHeight = 1.6f;
        static constexpr float DefaultAlpha = Pi / 2;
        static constexpr float DefaultBeta = 0.82f;
        static constexpr float Fov = 0.55f;
        static constexpr float MinRadius = 3;
        static constexpr float MaxRadius = 200;

        CameraPose pose{{}, DefaultAlpha, DefaultBeta, 16};
        WalkPose walk{{0, EyeHeight, 8}, -Pi / 2, -0.12f};

        Vec3 Position() const;
        // The point on the floor at the middle of attention: the orbit target,
        // or where the walker stands.
        Vec3 Focus() const;
        Mat4 View() const;
        Mat4 Projection(float aspect) const;
        // Distance range over which the scene fades into the sky.
        float FogStart() const;
        float FogEnd() const;

        // Held-key input, each -1..1: forward/back, right/left, turn right/left,
        // up/down (walk mode only). `fast` multiplies the speed.
        void SetGlide(float forward, float strafe, float turn, float rise, bool fast);
        bool Walking() const { return m_walking; }
        // Switches modes. Entering walk mode stands you a few steps in front
        // of what the orbit camera was looking at, facing it.
        void SetWalking(bool walking);
        // Walk mode: drag to look around (logical pixels).
        void Look(float dx, float dy);
        // Walk mode: stand at the front of `layout`, facing into it.
        void PlaceWalker(const Layout& layout);
        void SetObstacles(std::vector<Obstacle> obstacles) { m_obstacles = std::move(obstacles); }

        // Pointer deltas in logical pixels; wheel in scroll steps.
        void Orbit(float dx, float dy);
        void Pan(float dx, float dy);
        void Zoom(float steps);
        void StopInertia();

        // Starts an eased move to `to`; `done` runs when it lands.
        void FlyTo(const CameraPose& to, float seconds, std::function<void()> done = {});

        // Advances inertia and flights. Returns true while still moving.
        bool Step(float seconds);

        static CameraPose HomePose(const Layout& layout);

    private:
        void Clamp();
        Vec3 OrbitPosition() const;
        float Blend() const;

        OrbitInertia m_inertia;
        Glide m_glide;
        std::optional<Flight> m_flight;
        bool m_walking{};
        // 0 = orbit, 1 = walk; eased toward the current mode.
        float m_mode{};
        std::vector<Obstacle> m_obstacles;
    };
}
