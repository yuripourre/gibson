#include "Camera.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float MinBeta = 0.25f;
        constexpr float MaxBeta = 1.25f;
        constexpr float OrbitSpeed = 0.006f;
        constexpr float PanSpeed = 0.0016f;
        constexpr float ZoomSpeed = 0.09f;
        // Fraction of velocity kept per 60 Hz frame.
        constexpr float Inertia = 0.82f;
        constexpr float Epsilon = 1e-4f;

        float EaseInOutCubic(float t)
        {
            return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) / 2;
        }
    }

    Vec3 Camera::Position() const
    {
        const float s = std::sin(pose.beta);
        return pose.target + Vec3{std::cos(pose.alpha) * s, std::cos(pose.beta), std::sin(pose.alpha) * s} * pose.radius;
    }

    Mat4 Camera::View() const
    {
        return LookAt(Position(), pose.target, {0, 1, 0});
    }

    Mat4 Camera::Projection(float aspect) const
    {
        // A near plane that follows the zoom keeps depth precise for text lying
        // on the floor.
        return Perspective(Fov, aspect, std::max(0.3f, pose.radius * 0.02f), pose.radius * 8 + 50);
    }

    void Camera::Orbit(float dx, float dy)
    {
        m_flight.reset();
        // Grab-the-world feel: dragging right turns the scene right.
        m_alphaVelocity += dx * OrbitSpeed * (1 - Inertia);
        m_betaVelocity -= dy * OrbitSpeed * (1 - Inertia);
    }

    void Camera::Pan(float dx, float dy)
    {
        m_flight.reset();
        const float scale = pose.radius * PanSpeed * (1 - Inertia);
        m_panX -= dx * scale;
        m_panZ -= dy * scale;
    }

    void Camera::Zoom(float steps)
    {
        m_flight.reset();
        m_zoomVelocity += steps * ZoomSpeed * (1 - Inertia);
    }

    void Camera::StopInertia()
    {
        m_alphaVelocity = m_betaVelocity = m_zoomVelocity = m_panX = m_panZ = 0;
    }

    void Camera::FlyTo(const CameraPose& to, float seconds, std::function<void()> done)
    {
        StopInertia();
        CameraPose target = to;
        // Take the short way round if the user has orbited several turns.
        const float turn = 2 * Pi;
        target.alpha += std::round((pose.alpha - target.alpha) / turn) * turn;
        m_flight = Flight{pose, target, 0, seconds, std::move(done)};
    }

    bool Camera::Step(float seconds)
    {
        if (m_flight)
        {
            m_flight->elapsed += seconds;
            const float t = EaseInOutCubic(std::min(1.0f, m_flight->elapsed / m_flight->duration));
            const CameraPose& a = m_flight->from;
            const CameraPose& b = m_flight->to;
            pose.target = Lerp(a.target, b.target, t);
            pose.alpha = a.alpha + (b.alpha - a.alpha) * t;
            pose.beta = a.beta + (b.beta - a.beta) * t;
            pose.radius = a.radius + (b.radius - a.radius) * t;
            if (t >= 1)
            {
                auto done = std::move(m_flight->done);
                m_flight.reset();
                if (done)
                {
                    done();
                }
            }
            return true;
        }

        // Velocities are per 60 Hz frame; scale to the real frame time.
        const float frames = std::min(seconds * 60, 3.0f);
        pose.alpha += m_alphaVelocity * frames;
        pose.beta += m_betaVelocity * frames;
        pose.radius *= 1 + m_zoomVelocity * frames;

        // Pan along the ground, relative to where the camera faces.
        const Vec3 right{std::sin(pose.alpha), 0, -std::cos(pose.alpha)};
        const Vec3 forward{-std::cos(pose.alpha), 0, -std::sin(pose.alpha)};
        pose.target += (right * m_panX - forward * m_panZ) * frames;

        const float decay = std::pow(Inertia, frames);
        m_alphaVelocity *= decay;
        m_betaVelocity *= decay;
        m_zoomVelocity *= decay;
        m_panX *= decay;
        m_panZ *= decay;
        Clamp();

        const bool moving = std::fabs(m_alphaVelocity) > Epsilon || std::fabs(m_betaVelocity) > Epsilon ||
            std::fabs(m_zoomVelocity) > Epsilon || std::fabs(m_panX) > Epsilon * pose.radius ||
            std::fabs(m_panZ) > Epsilon * pose.radius;
        if (!moving)
        {
            StopInertia();
        }
        return moving;
    }

    void Camera::Clamp()
    {
        pose.beta = std::clamp(pose.beta, MinBeta, MaxBeta);
        pose.radius = std::clamp(pose.radius, MinRadius, MaxRadius);
    }

    CameraPose Camera::HomePose(const Layout& layout)
    {
        const float span = std::max(layout.width, layout.depth * 1.3f);
        const float radius = std::min(180.0f, std::max(11.0f, span * 1.35f + 4));
        return {{0, 0, layout.depth * 0.06f}, DefaultAlpha, DefaultBeta, radius};
    }
}
