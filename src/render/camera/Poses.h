#pragma once

#include "VecMath.h"

namespace Gibson
{
    struct CameraPose
    {
        Vec3 target;
        // Around Y (π/2 puts the camera on +z), and from straight up.
        float alpha;
        float beta;
        float radius;
    };

    // Eye-level camera for walk mode. `yaw` is the heading in the ground plane
    // (-π/2 faces -z), `pitch` looks up (+) or down (-).
    struct WalkPose
    {
        Vec3 eye;
        float yaw;
        float pitch;
    };

    // A block to walk around: an axis-aligned square footprint, `top` high.
    struct Obstacle
    {
        float x, z, half, top;
    };
}
