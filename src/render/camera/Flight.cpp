#include "Flight.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    float EaseInOutCubic(float t)
    {
        return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) / 2;
    }

    Flight::Flight(const CameraPose& from, const CameraPose& to, float seconds, std::function<void()> done)
        : m_from{from}
        , m_to{to}
        , m_duration{seconds}
        , m_done{std::move(done)}
    {
        // Take the short way round if the user has orbited several turns.
        const float turn = 2 * Pi;
        m_to.alpha += std::round((from.alpha - m_to.alpha) / turn) * turn;
    }

    bool Flight::Step(float seconds, CameraPose& pose)
    {
        m_elapsed += seconds;
        const float t = EaseInOutCubic(std::min(1.0f, m_elapsed / m_duration));
        pose.target = Lerp(m_from.target, m_to.target, t);
        pose.alpha = m_from.alpha + (m_to.alpha - m_from.alpha) * t;
        pose.beta = m_from.beta + (m_to.beta - m_from.beta) * t;
        pose.radius = m_from.radius + (m_to.radius - m_from.radius) * t;
        return t >= 1;
    }
}
