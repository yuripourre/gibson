#pragma once

#include "Layout.h"
#include "math.h"

#include <functional>
#include <optional>

namespace Gibson
{
    struct CameraPose
    {
        Vec3 target;
        float alpha;
        float beta;
        float radius;
    };

    // Orbit camera looking down at the grid: left drag orbits, middle drag pans,
    // the wheel zooms, all with inertia. `alpha` is the angle around Y (π/2 puts
    // the camera on +z), `beta` the angle from straight up.
    class Camera
    {
    public:
        static constexpr float DefaultAlpha = Pi / 2;
        static constexpr float DefaultBeta = 0.82f;
        static constexpr float Fov = 0.55f;
        static constexpr float MinRadius = 3;
        static constexpr float MaxRadius = 200;

        CameraPose pose{{}, DefaultAlpha, DefaultBeta, 16};

        Vec3 Position() const;
        Mat4 View() const;
        Mat4 Projection(float aspect) const;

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

        float m_alphaVelocity{};
        float m_betaVelocity{};
        float m_zoomVelocity{};
        float m_panX{};
        float m_panZ{};

        struct Flight
        {
            CameraPose from;
            CameraPose to;
            float elapsed;
            float duration;
            std::function<void()> done;
        };
        std::optional<Flight> m_flight;
    };
}
