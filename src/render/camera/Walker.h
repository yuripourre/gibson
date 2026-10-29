#pragma once

#include "Poses.h"

#include <vector>

namespace Gibson
{
    // Turns the walker's head by a drag (logical pixels), pitch kept in range.
    void Look(WalkPose& walk, float dx, float dy);

    // Where the walker looks.
    Vec3 WalkDirection(const WalkPose& walk);

    // Pushes the walker's body (a circle) out of any block it walks into,
    // unless it is up above the block.
    void PushOutOfObstacles(Vec3& eye, const std::vector<Obstacle>& obstacles);
}
