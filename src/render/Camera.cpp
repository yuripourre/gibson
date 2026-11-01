#include "Camera.h"

#include "camera/Walker.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float MinBeta = 0.25f;
        constexpr float MaxBeta = 1.25f;

        // Glide speeds: orbit glide scales with the zoom so it feels the same
        // at any distance; walking is a brisk pace.
        constexpr float OrbitGlidePerRadius = 0.85f;
        constexpr float WalkSpeed = 4.5f;
        constexpr float ModeRate = 3.2f;
        constexpr float MinEye = 0.35f;
        constexpr float MaxEye = 40;
        constexpr float WalkFogStart = 30;
        constexpr float WalkFogEnd = 110;
        constexpr float WalkNear = 0.05f;
        constexpr float WalkFar = 500;
    }

    Vec3 Camera::OrbitPosition() const
    {
        const float s = std::sin(pose.beta);
        return pose.target + Vec3{std::cos(pose.alpha) * s, std::cos(pose.beta), std::sin(pose.alpha) * s} * pose.radius;
    }

    float Camera::Blend() const
    {
        return EaseInOutCubic(m_mode);
    }

    Vec3 Camera::Position() const
    {
        return Lerp(OrbitPosition(), walk.eye, Blend());
    }

    Vec3 Camera::Focus() const
    {
        return Lerp(pose.target, walk.eye, Blend());
    }

    Mat4 Camera::View() const
    {
        // Blend both the eye and the point looked at, so switching modes
        // swoops down (or up) instead of cutting.
        const float t = Blend();
        const Vec3 eye = Lerp(OrbitPosition(), walk.eye, t);
        const Vec3 look = Lerp(pose.target, walk.eye + WalkDirection(walk) * 6, t);
        return LookAt(eye, look, {0, 1, 0});
    }

    Mat4 Camera::Projection(float aspect) const
    {
        // A near plane that follows the zoom keeps depth precise up close.
        const float t = Blend();
        const float zNear = std::max(0.3f, pose.radius * 0.02f) * (1 - t) + WalkNear * t;
        const float zFar = (pose.radius * 8 + 50) * (1 - t) + WalkFar * t;
        return Perspective(Fov + 0.35f * t, aspect, zNear, zFar);
    }

    float Camera::FogStart() const
    {
        const float t = Blend();
        return pose.radius * 1.5f * (1 - t) + WalkFogStart * t;
    }

    float Camera::FogEnd() const
    {
        const float t = Blend();
        return pose.radius * 3.5f * (1 - t) + WalkFogEnd * t;
    }

    void Camera::SetGlide(float forward, float strafe, float turn, float rise, bool fast)
    {
        m_glide.Set(forward, strafe, turn, rise, fast);
        if (m_glide.Held())
        {
            m_flight.reset();
        }
    }

    void Camera::SetWalking(bool walking)
    {
        if (walking == m_walking)
        {
            return;
        }
        m_flight.reset();
        m_walking = walking;
        if (walking)
        {
            // Stand back from the orbit target, facing it the way the camera did.
            const float back = std::clamp(pose.radius * 0.45f, 3.0f, 12.0f);
            walk.eye = pose.target + Vec3{std::cos(pose.alpha), 0, std::sin(pose.alpha)} * back;
            walk.eye.y = EyeHeight;
            walk.yaw = pose.alpha + Pi;
            walk.pitch = -0.12f;
            PushOutOfObstacles(walk.eye, m_obstacles);
        }
        else
        {
            // Look down at where you were looking, from where you were.
            const Vec3 forward{std::cos(walk.yaw), 0, std::sin(walk.yaw)};
            pose.target = Vec3{walk.eye.x, 0, walk.eye.z} + forward * 6;
            pose.alpha = walk.yaw + Pi;
            pose.beta = DefaultBeta;
            pose.radius = std::max(pose.radius, 14.0f);
        }
    }

    void Camera::Look(float dx, float dy)
    {
        Gibson::Look(walk, dx, dy);
    }

    void Camera::PlaceWalker(const Layout& layout)
    {
        walk.eye = {layout.centerX, EyeHeight, layout.centerZ + layout.depth / 2 + 4};
        walk.yaw = -Pi / 2;
        walk.pitch = -0.12f;
        m_glide.Stop();
    }

    void Camera::Orbit(float dx, float dy)
    {
        m_flight.reset();
        m_inertia.Orbit(dx, dy);
    }

    void Camera::Pan(float dx, float dy)
    {
        m_flight.reset();
        m_inertia.Pan(dx, dy, pose.radius);
    }

    void Camera::Zoom(float steps)
    {
        m_flight.reset();
        m_inertia.Zoom(steps);
    }

    void Camera::StopInertia()
    {
        m_inertia.Stop();
    }

    void Camera::FlyTo(const CameraPose& to, float seconds, std::function<void()> done)
    {
        StopInertia();
        m_flight.emplace(pose, to, seconds, std::move(done));
    }

    bool Camera::Step(float seconds)
    {
        // Orbit glide scales with the zoom so it feels the same at any
        // distance; walking is a brisk pace.
        bool moving = m_glide.Step(seconds, m_walking ? WalkSpeed : pose.radius * OrbitGlidePerRadius);
        if (moving && m_walking)
        {
            m_glide.Move(seconds, walk, MinEye, MaxEye);
            PushOutOfObstacles(walk.eye, m_obstacles);
        }
        else if (moving)
        {
            m_glide.Move(seconds, pose);
        }

        const float mode = m_walking ? 1.0f : 0.0f;
        if (m_mode != mode)
        {
            m_mode = m_walking ? std::min(1.0f, m_mode + ModeRate * seconds) : std::max(0.0f, m_mode - ModeRate * seconds);
            moving = true;
        }

        if (m_flight)
        {
            if (m_flight->Step(seconds, pose))
            {
                auto done = m_flight->TakeDone();
                m_flight.reset();
                if (done)
                {
                    done();
                }
            }
            return true;
        }

        const bool coasting = m_inertia.Step(seconds, pose);
        Clamp();
        return moving || coasting;
    }

    void Camera::Clamp()
    {
        pose.beta = std::clamp(pose.beta, MinBeta, MaxBeta);
        pose.radius = std::clamp(pose.radius, MinRadius, MaxRadius);
    }

    std::vector<Obstacle> ObstaclesFor(const Layout& layout)
    {
        std::vector<Obstacle> obstacles;
        obstacles.reserve(layout.items.size());
        for (const Item& item : layout.items)
        {
            obstacles.push_back({item.x, item.z, item.footprint / 2, item.top});
        }
        return obstacles;
    }

    CameraPose Camera::HomePose(const Layout& layout)
    {
        const float span = std::max(layout.width, layout.depth * 1.3f);
        const float radius = std::min(180.0f, std::max(11.0f, span * 1.35f + 4));
        return {{layout.centerX, 0, layout.centerZ + layout.depth * 0.06f}, DefaultAlpha, DefaultBeta, radius};
    }
}
