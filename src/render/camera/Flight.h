#pragma once

#include "Poses.h"

#include <functional>

namespace Gibson
{
    float EaseInOutCubic(float t);

    // An eased move of the orbit camera from one pose to another, taking the
    // short way round; `done` runs when it lands.
    class Flight
    {
    public:
        Flight(const CameraPose& from, const CameraPose& to, float seconds, std::function<void()> done);

        // Moves `pose` along by `seconds`; returns true once landed.
        bool Step(float seconds, CameraPose& pose);
        // What to call once landed (moved out, so it runs once).
        std::function<void()> TakeDone() { return std::move(m_done); }

    private:
        CameraPose m_from;
        CameraPose m_to;
        float m_elapsed{};
        float m_duration;
        std::function<void()> m_done;
    };
}
