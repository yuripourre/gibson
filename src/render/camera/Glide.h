#pragma once

#include "Poses.h"

namespace Gibson
{
    // Held keys as a velocity that eases toward what they ask for: forward,
    // strafe and rise along the floor (units/s), and turning (rad/s).
    class Glide
    {
    public:
        // Each -1..1; `fast` multiplies the speed.
        void Set(float forward, float strafe, float turn, float rise, bool fast);
        void Stop();
        bool Held() const;

        // Eases toward the keys over `seconds` at `speed` units/s; false
        // (and still) once nothing is held and it has come to rest.
        bool Step(float seconds, float speed);

        // Glides an orbit pose: the target moves along the floor and turning
        // orbits it, like turning your head.
        void Move(float seconds, CameraPose& pose) const;
        // Glides a walker; `minEye`/`maxEye` bound how high it can rise.
        void Move(float seconds, WalkPose& walk, float minEye, float maxEye) const;

        bool Fast() const { return m_fast; }

    private:
        // Asked for by the keys, and current.
        Vec3 m_input{};
        float m_turnInput{};
        bool m_fast{};
        Vec3 m_velocity{};
        float m_turn{};
    };
}
