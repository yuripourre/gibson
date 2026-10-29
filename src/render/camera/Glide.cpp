#include "Glide.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float FastFactor = 2.6f;
        constexpr float TurnSpeed = 1.7f;
        // How quickly the velocity follows the keys (per second).
        constexpr float Response = 9;
    }

    void Glide::Set(float forward, float strafe, float turn, float rise, bool fast)
    {
        m_input = {strafe, rise, forward};
        m_turnInput = turn;
        m_fast = fast;
    }

    void Glide::Stop()
    {
        m_velocity = {};
        m_turn = 0;
    }

    bool Glide::Held() const
    {
        return Length(m_input) != 0 || m_turnInput != 0;
    }

    bool Glide::Step(float seconds, float speed)
    {
        const float factor = m_fast ? FastFactor : 1;
        const Vec3 wanted = m_input * (speed * factor);
        const float wantedTurn = m_turnInput * TurnSpeed * (m_fast ? 1.5f : 1);
        const float follow = 1 - std::exp(-Response * seconds);
        m_velocity = m_velocity + (wanted - m_velocity) * follow;
        m_turn += (wantedTurn - m_turn) * follow;
        if (Length(wanted) == 0 && wantedTurn == 0 && Length(m_velocity) < 0.01f && std::fabs(m_turn) < 0.002f)
        {
            Stop();
            return false;
        }
        return true;
    }

    void Glide::Move(float seconds, CameraPose& pose) const
    {
        const Vec3 right{std::sin(pose.alpha), 0, -std::cos(pose.alpha)};
        const Vec3 forward{-std::cos(pose.alpha), 0, -std::sin(pose.alpha)};
        pose.target += (forward * m_velocity.z + right * m_velocity.x) * seconds;
        pose.alpha -= m_turn * seconds;
    }

    void Glide::Move(float seconds, WalkPose& walk, float minEye, float maxEye) const
    {
        const Vec3 forward{std::cos(walk.yaw), 0, std::sin(walk.yaw)};
        const Vec3 right{-forward.z, 0, forward.x};
        walk.eye += (forward * m_velocity.z + right * m_velocity.x) * seconds;
        walk.eye.y = std::clamp(walk.eye.y + m_velocity.y * seconds, minEye, maxEye);
        walk.yaw += m_turn * seconds;
    }
}
