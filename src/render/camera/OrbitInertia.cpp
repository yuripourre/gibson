#include "OrbitInertia.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float OrbitSpeed = 0.006f;
        constexpr float PanSpeed = 0.0016f;
        constexpr float ZoomSpeed = 0.09f;
        // Fraction of velocity kept per 60 Hz frame.
        constexpr float Inertia = 0.82f;
        constexpr float Epsilon = 1e-4f;
    }

    void OrbitInertia::Orbit(float dx, float dy)
    {
        // Grab-the-world feel: dragging right turns the scene right.
        m_alpha += dx * OrbitSpeed * (1 - Inertia);
        m_beta -= dy * OrbitSpeed * (1 - Inertia);
    }

    void OrbitInertia::Pan(float dx, float dy, float radius)
    {
        const float scale = radius * PanSpeed * (1 - Inertia);
        m_panX -= dx * scale;
        m_panZ -= dy * scale;
    }

    void OrbitInertia::Zoom(float steps)
    {
        m_zoom += steps * ZoomSpeed * (1 - Inertia);
    }

    void OrbitInertia::Stop()
    {
        m_alpha = m_beta = m_zoom = m_panX = m_panZ = 0;
    }

    bool OrbitInertia::Step(float seconds, CameraPose& pose)
    {
        // Velocities are per 60 Hz frame; scale to the real frame time.
        const float frames = std::min(seconds * 60, 3.0f);
        pose.alpha += m_alpha * frames;
        pose.beta += m_beta * frames;
        pose.radius *= 1 + m_zoom * frames;

        // Pan along the ground, relative to where the camera faces.
        const Vec3 right{std::sin(pose.alpha), 0, -std::cos(pose.alpha)};
        const Vec3 forward{-std::cos(pose.alpha), 0, -std::sin(pose.alpha)};
        pose.target += (right * m_panX - forward * m_panZ) * frames;

        const float decay = std::pow(Inertia, frames);
        m_alpha *= decay;
        m_beta *= decay;
        m_zoom *= decay;
        m_panX *= decay;
        m_panZ *= decay;

        const bool coasting = std::fabs(m_alpha) > Epsilon || std::fabs(m_beta) > Epsilon || std::fabs(m_zoom) > Epsilon ||
            std::fabs(m_panX) > Epsilon * pose.radius || std::fabs(m_panZ) > Epsilon * pose.radius;
        if (!coasting)
        {
            Stop();
        }
        return coasting;
    }
}
