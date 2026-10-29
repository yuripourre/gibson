#pragma once

#include "Poses.h"

namespace Gibson
{
    // Dragging and the wheel as velocities that carry on and die away: orbit
    // around the target, pan along the ground, zoom in and out.
    class OrbitInertia
    {
    public:
        // Pointer deltas in logical pixels; wheel in scroll steps. Panning
        // scales with `radius`, so it feels the same at any zoom.
        void Orbit(float dx, float dy);
        void Pan(float dx, float dy, float radius);
        void Zoom(float steps);
        void Stop();

        // Moves `pose` by what is left of the velocities over `seconds`;
        // returns whether it is still coasting (and stops when it is not).
        bool Step(float seconds, CameraPose& pose);

    private:
        float m_alpha{}, m_beta{}, m_zoom{};
        float m_panX{}, m_panZ{};
    };
}
