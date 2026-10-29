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

        // Glide speeds: orbit glide scales with the zoom so it feels the same
        // at any distance; walking is a brisk pace.
        constexpr float OrbitGlidePerRadius = 0.85f;
        constexpr float WalkSpeed = 4.5f;
        constexpr float FastFactor = 2.6f;
        constexpr float TurnSpeed = 1.7f;
        // How quickly glide velocity follows the keys (per second).
        constexpr float GlideResponse = 9;
        constexpr float ModeRate = 3.2f;
        constexpr float LookSpeed = 0.0045f;
        constexpr float MaxPitch = 1.35f;
        constexpr float BodyRadius = 0.35f;
        constexpr float MinEye = 0.35f;
        constexpr float MaxEye = 40;
        constexpr float WalkFogStart = 30;
        constexpr float WalkFogEnd = 110;
        constexpr float WalkNear = 0.05f;
        constexpr float WalkFar = 500;

        float EaseInOutCubic(float t)
        {
            return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) / 2;
        }
    }

    Vec3 Camera::OrbitPosition() const
    {
        const float s = std::sin(pose.beta);
        return pose.target + Vec3{std::cos(pose.alpha) * s, std::cos(pose.beta), std::sin(pose.alpha) * s} * pose.radius;
    }

    Vec3 Camera::WalkDirection() const
    {
        const float c = std::cos(walk.pitch);
        return {std::cos(walk.yaw) * c, std::sin(walk.pitch), std::sin(walk.yaw) * c};
    }

    float Camera::Blend() const
    {
        return EaseInOutCubic(m_mode);
    }

    Vec3 Camera::Position() const
    {
        return Lerp(OrbitPosition(), walk.eye, Blend());
    }

    Mat4 Camera::View() const
    {
        // Blend both the eye and the point looked at, so switching modes
        // swoops down (or up) instead of cutting.
        const float t = Blend();
        const Vec3 eye = Lerp(OrbitPosition(), walk.eye, t);
        const Vec3 look = Lerp(pose.target, walk.eye + WalkDirection() * 6, t);
        return LookAt(eye, look, {0, 1, 0});
    }

    Mat4 Camera::Projection(float aspect) const
    {
        // A near plane that follows the zoom keeps depth precise for text lying
        // on the floor.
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
        m_glideInput = {strafe, rise, forward};
        m_turnInput = turn;
        m_fast = fast;
        if (forward != 0 || strafe != 0 || turn != 0 || rise != 0)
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
            Collide();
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
        walk.yaw += dx * LookSpeed;
        walk.pitch = std::clamp(walk.pitch - dy * LookSpeed, -MaxPitch, MaxPitch);
    }

    void Camera::PlaceWalker(const Layout& layout)
    {
        walk.eye = {layout.centerX, EyeHeight, layout.centerZ + layout.depth / 2 + 4};
        walk.yaw = -Pi / 2;
        walk.pitch = -0.12f;
        m_glide = {};
        m_turn = 0;
    }

    void Camera::Collide()
    {
        for (const Obstacle& o : m_obstacles)
        {
            if (walk.eye.y > o.top + 0.3f)
            {
                continue;
            }
            // Push the body circle out of the square footprint.
            const float cx = std::clamp(walk.eye.x, o.x - o.half, o.x + o.half);
            const float cz = std::clamp(walk.eye.z, o.z - o.half, o.z + o.half);
            const float dx = walk.eye.x - cx;
            const float dz = walk.eye.z - cz;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d >= BodyRadius)
            {
                continue;
            }
            if (d > 1e-5f)
            {
                walk.eye.x = cx + dx / d * BodyRadius;
                walk.eye.z = cz + dz / d * BodyRadius;
            }
            else
            {
                // Inside the block: leave by the nearest side.
                const float left = walk.eye.x - (o.x - o.half), right = (o.x + o.half) - walk.eye.x;
                const float back = walk.eye.z - (o.z - o.half), front = (o.z + o.half) - walk.eye.z;
                const float nearest = std::min({left, right, back, front});
                if (nearest == left)
                {
                    walk.eye.x = o.x - o.half - BodyRadius;
                }
                else if (nearest == right)
                {
                    walk.eye.x = o.x + o.half + BodyRadius;
                }
                else if (nearest == back)
                {
                    walk.eye.z = o.z - o.half - BodyRadius;
                }
                else
                {
                    walk.eye.z = o.z + o.half + BodyRadius;
                }
            }
        }
    }

    bool Camera::StepGlide(float seconds)
    {
        const float speed = (m_walking ? WalkSpeed : pose.radius * OrbitGlidePerRadius) * (m_fast ? FastFactor : 1);
        const Vec3 wanted = m_glideInput * speed;
        const float wantedTurn = m_turnInput * TurnSpeed * (m_fast ? 1.5f : 1);
        const float follow = 1 - std::exp(-GlideResponse * seconds);
        m_glide = m_glide + (wanted - m_glide) * follow;
        m_turn += (wantedTurn - m_turn) * follow;

        const bool idle = Length(wanted) == 0 && wantedTurn == 0;
        if (idle && Length(m_glide) < 0.01f && std::fabs(m_turn) < 0.002f)
        {
            m_glide = {};
            m_turn = 0;
            return false;
        }

        if (m_walking)
        {
            const Vec3 forward{std::cos(walk.yaw), 0, std::sin(walk.yaw)};
            const Vec3 right{-forward.z, 0, forward.x};
            walk.eye += (forward * m_glide.z + right * m_glide.x) * seconds;
            walk.eye.y = std::clamp(walk.eye.y + m_glide.y * seconds, MinEye, MaxEye);
            walk.yaw += m_turn * seconds;
            Collide();
        }
        else
        {
            const Vec3 right{std::sin(pose.alpha), 0, -std::cos(pose.alpha)};
            const Vec3 forward{-std::cos(pose.alpha), 0, -std::sin(pose.alpha)};
            pose.target += (forward * m_glide.z + right * m_glide.x) * seconds;
            // Turning orbits around the target, like turning your head.
            pose.alpha -= m_turn * seconds;
        }
        return true;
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
        bool moving = StepGlide(seconds);
        const float mode = m_walking ? 1.0f : 0.0f;
        if (m_mode != mode)
        {
            m_mode = m_walking ? std::min(1.0f, m_mode + ModeRate * seconds) : std::max(0.0f, m_mode - ModeRate * seconds);
            moving = true;
        }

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

        const bool coasting = std::fabs(m_alphaVelocity) > Epsilon || std::fabs(m_betaVelocity) > Epsilon ||
            std::fabs(m_zoomVelocity) > Epsilon || std::fabs(m_panX) > Epsilon * pose.radius ||
            std::fabs(m_panZ) > Epsilon * pose.radius;
        if (!coasting)
        {
            StopInertia();
        }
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
