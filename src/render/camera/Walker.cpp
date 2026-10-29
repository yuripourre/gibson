#include "Walker.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float LookSpeed = 0.0045f;
        constexpr float MaxPitch = 1.35f;
        constexpr float BodyRadius = 0.35f;
    }

    void Look(WalkPose& walk, float dx, float dy)
    {
        walk.yaw += dx * LookSpeed;
        walk.pitch = std::clamp(walk.pitch - dy * LookSpeed, -MaxPitch, MaxPitch);
    }

    Vec3 WalkDirection(const WalkPose& walk)
    {
        const float c = std::cos(walk.pitch);
        return {std::cos(walk.yaw) * c, std::sin(walk.pitch), std::sin(walk.yaw) * c};
    }

    void PushOutOfObstacles(Vec3& eye, const std::vector<Obstacle>& obstacles)
    {
        for (const Obstacle& o : obstacles)
        {
            if (eye.y > o.top + 0.3f)
            {
                continue;
            }
            // Push the body circle out of the square footprint.
            const float cx = std::clamp(eye.x, o.x - o.half, o.x + o.half);
            const float cz = std::clamp(eye.z, o.z - o.half, o.z + o.half);
            const float dx = eye.x - cx;
            const float dz = eye.z - cz;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d >= BodyRadius)
            {
                continue;
            }
            if (d > 1e-5f)
            {
                eye.x = cx + dx / d * BodyRadius;
                eye.z = cz + dz / d * BodyRadius;
            }
            else
            {
                // Inside the block: leave by the nearest side.
                const float left = eye.x - (o.x - o.half), right = (o.x + o.half) - eye.x;
                const float back = eye.z - (o.z - o.half), front = (o.z + o.half) - eye.z;
                const float nearest = std::min({left, right, back, front});
                if (nearest == left)
                {
                    eye.x = o.x - o.half - BodyRadius;
                }
                else if (nearest == right)
                {
                    eye.x = o.x + o.half + BodyRadius;
                }
                else if (nearest == back)
                {
                    eye.z = o.z - o.half - BodyRadius;
                }
                else
                {
                    eye.z = o.z + o.half + BodyRadius;
                }
            }
        }
    }
}
