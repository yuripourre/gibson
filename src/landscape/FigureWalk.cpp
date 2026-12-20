#include "FigureWalk.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float WalkSpeed = 0.6f;
        constexpr float RunSpeed = 1.9f;
        constexpr float WalkTurn = 6.0f;
        constexpr float RunTurn = 12.0f;
        constexpr float MaxStep = 0.1f;
        constexpr float MinTrip = 1.0f;
        constexpr float MaxTrip = 9.0f;
        constexpr float MinPadTrip = 0.5f;
        constexpr int PadTries = 24;
        constexpr int TargetTries = 8;
        // How far a figure may start from a blocked cell and still leave it.
        constexpr float OwnSpot = 0.6f;
        constexpr float Arrived = 0.03f;
        constexpr float Lift = 14.0f;
        constexpr float BobHertz = 2.4f;
        // A picked-up figure hangs this high over the floor, rises and follows the pointer at these rates, and sways a little.
        constexpr float HoldHeight = 0.9f;
        constexpr float HoldRise = 10.0f;
        constexpr float HoldFollow = 12.0f;
        constexpr float HoldSway = 0.04f;
        constexpr float SwayHertz = 0.9f;
        // Dropped, it falls under this pull, and bounces once if it lands hard.
        constexpr float Gravity = 20.0f;
        constexpr float BounceBelow = -2.0f;
        constexpr float BounceKeeps = 0.25f;
        constexpr float GlideToLanding = 14.0f;
        constexpr float SettleRest = 0.6f;
        constexpr float LandingSearch = 4.0f;
        constexpr float LandingStep = 0.25f;

        // A figure's body may be this tall before it is blocked, and what stands this far over a surface blocks it.
        constexpr float StepUp = 0.3f;
        // A solid whose foot is this much over the surface hangs above it, and does not block.
        constexpr float Hanging = 0.35f;

        float Wrap(float angle)
        {
            while (angle > Pi)
            {
                angle -= 2 * Pi;
            }
            while (angle < -Pi)
            {
                angle += 2 * Pi;
            }
            return angle;
        }
    }

    float WalkBob(float now, float height)
    {
        return height * WalkBobHeight * std::fabs(std::sin(now * Pi * BobHertz));
    }

    WalkMap::WalkMap(float minX, float maxX, float minZ, float maxZ, float cell)
        : m_minX{minX}, m_maxX{maxX}, m_minZ{minZ}, m_maxZ{maxZ}, m_cell{cell}
    {
        m_cols = std::max(0, static_cast<int>(std::ceil((maxX - minX) / cell)));
        m_rows = std::max(0, static_cast<int>(std::ceil((maxZ - minZ) / cell)));
        if (m_cols > 0 && m_rows > 0)
        {
            m_height.assign(static_cast<size_t>(m_cols) * static_cast<size_t>(m_rows), 0.0f);
            m_blocked.assign(m_height.size(), 0);
        }
        else
        {
            m_cols = m_rows = 0;
        }
    }

    int WalkMap::Index(float x, float z) const
    {
        if (m_height.empty() || x < m_minX || x >= m_maxX || z < m_minZ || z >= m_maxZ)
        {
            return -1;
        }
        const int column = std::min(m_cols - 1, static_cast<int>((x - m_minX) / m_cell));
        const int row = std::min(m_rows - 1, static_cast<int>((z - m_minZ) / m_cell));
        return row * m_cols + column;
    }

    void WalkMap::AddSurface(float minX, float maxX, float minZ, float maxZ, float height)
    {
        if (m_height.empty())
        {
            return;
        }
        // Cells whose center the slab covers.
        const int c0 = std::max(0, static_cast<int>(std::ceil((minX - m_minX) / m_cell - 0.5f)));
        const int c1 = std::min(m_cols - 1, static_cast<int>(std::floor((maxX - m_minX) / m_cell - 0.5f)));
        const int r0 = std::max(0, static_cast<int>(std::ceil((minZ - m_minZ) / m_cell - 0.5f)));
        const int r1 = std::min(m_rows - 1, static_cast<int>(std::floor((maxZ - m_minZ) / m_cell - 0.5f)));
        for (int r = r0; r <= r1; ++r)
        {
            for (int c = c0; c <= c1; ++c)
            {
                float& at = m_height[static_cast<size_t>(r * m_cols + c)];
                at = std::max(at, height);
            }
        }
    }

    void WalkMap::AddSolid(float minX, float maxX, float minZ, float maxZ, float y0, float y1)
    {
        if (m_height.empty())
        {
            return;
        }
        // Every cell the box touches.
        const int c0 = std::max(0, static_cast<int>(std::floor((minX - m_minX) / m_cell)));
        const int c1 = std::min(m_cols - 1, static_cast<int>(std::floor((maxX - m_minX) / m_cell)));
        const int r0 = std::max(0, static_cast<int>(std::floor((minZ - m_minZ) / m_cell)));
        const int r1 = std::min(m_rows - 1, static_cast<int>(std::floor((maxZ - m_minZ) / m_cell)));
        for (int r = r0; r <= r1; ++r)
        {
            for (int c = c0; c <= c1; ++c)
            {
                const size_t i = static_cast<size_t>(r * m_cols + c);
                const float surface = m_height[i];
                if (y1 > surface + StepUp && y0 < surface + Hanging)
                {
                    m_blocked[i] = 1;
                }
            }
        }
    }

    bool WalkMap::Free(float x, float z) const
    {
        const int i = Index(x, z);
        return i >= 0 && !m_blocked[static_cast<size_t>(i)];
    }

    float WalkMap::HeightAt(float x, float z) const
    {
        const int i = Index(x, z);
        return i >= 0 ? m_height[static_cast<size_t>(i)] : 0.0f;
    }

    bool WalkMap::SegmentFree(float x0, float z0, float x1, float z1, float skip) const
    {
        const float length = std::hypot(x1 - x0, z1 - z0);
        const int steps = std::max(1, static_cast<int>(std::ceil(length / (m_cell * 0.5f))));
        for (int i = 1; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            if (t * length <= skip)
            {
                continue;
            }
            if (!Free(x0 + (x1 - x0) * t, z0 + (z1 - z0) * t))
            {
                return false;
            }
        }
        return true;
    }

    FigureWalkers::FigureWalkers(Random random)
        : m_random{std::move(random)}
    {
        if (!m_random)
        {
            m_random = [seed = uint32_t{2463534242u}]() mutable {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                return static_cast<double>(seed) / 4294967296.0;
            };
        }
    }

    void FigureWalkers::Begin(float now, bool roaming, bool recall)
    {
        m_dt = m_started ? std::clamp(now - m_last, 0.0f, MaxStep) : 0.0f;
        m_last = now;
        m_started = true;
        m_roaming = roaming;
        m_recall = recall;
        ++m_pass;
        m_mobileNow = 0;
        m_awayNow = 0;
    }

    void FigureWalkers::End()
    {
        std::erase_if(m_states, [&](const auto& entry) { return entry.second.stamp != m_pass; });
        m_mobile = m_mobileNow;
        m_away = m_awayNow;
    }

    FigurePlacer FigureWalkers::Placer()
    {
        return [this](const std::string& id, float x, float y, float z, bool mobile, const FigureBounds& bounds) { return Place(id, x, y, z, mobile, bounds); };
    }

    float FigureWalkers::GroundAt(const State& state, float x, float z) const
    {
        return m_map.Valid() && m_map.Free(x, z) ? m_map.HeightAt(x, z) : state.surface;
    }

    bool FigureWalkers::CanGrab(const std::string& id) const
    {
        const auto found = m_states.find(id);
        return found != m_states.end() && found->second.grabbable;
    }

    bool FigureWalkers::Grab(const std::string& id)
    {
        const auto found = m_states.find(id);
        if (found == m_states.end() || !found->second.grabbable)
        {
            return false;
        }
        Release();
        State& state = found->second;
        state.held = true;
        state.falling = false;
        state.hasTarget = false;
        state.walking = false;
        state.surface = state.y - state.lift;
        state.fallSpeed = 0;
        m_heldId = id;
        m_holdX = state.x;
        m_holdZ = state.z;
        return true;
    }

    void FigureWalkers::HoldAt(float x, float z)
    {
        m_holdX = x;
        m_holdZ = z;
    }

    void FigureWalkers::Release()
    {
        if (m_heldId.empty())
        {
            return;
        }
        const auto found = m_states.find(m_heldId);
        m_heldId.clear();
        if (found == m_states.end())
        {
            return;
        }
        State& state = found->second;
        state.held = false;
        state.falling = true;
        state.fallSpeed = 0;
        state.landX = m_holdX;
        state.landZ = m_holdZ;
        if (m_map.Valid() && !m_map.Free(state.landX, state.landZ))
        {
            // Not onto a wall or off the floor: the nearest free spot.
            bool found = false;
            for (float radius = LandingStep; radius <= LandingSearch && !found; radius += LandingStep)
            {
                for (int k = 0; k < 16 && !found; ++k)
                {
                    const float angle = static_cast<float>(k) * Pi / 8;
                    const float x = m_holdX + std::sin(angle) * radius;
                    const float z = m_holdZ + std::cos(angle) * radius;
                    if (m_map.Free(x, z))
                    {
                        state.landX = x;
                        state.landZ = z;
                        found = true;
                    }
                }
            }
            if (!found)
            {
                state.landX = state.homeX;
                state.landZ = state.homeZ;
            }
        }
    }

    void FigureWalkers::PickTarget(State& state, const FigureBounds& bounds)
    {
        for (int attempt = 0; attempt < (bounds.set ? PadTries : TargetTries); ++attempt)
        {
            float x = 0;
            float z = 0;
            if (bounds.set)
            {
                // Anywhere on its pad, but not on the spot.
                x = bounds.minX + Rand() * (bounds.maxX - bounds.minX);
                z = bounds.minZ + Rand() * (bounds.maxZ - bounds.minZ);
                if (std::hypot(x - state.x, z - state.z) < MinPadTrip)
                {
                    continue;
                }
            }
            else
            {
                const float angle = Rand() * 2 * Pi;
                const float trip = MinTrip + Rand() * (MaxTrip - MinTrip);
                x = state.x + std::sin(angle) * trip;
                z = state.z + std::cos(angle) * trip;
            }
            if (m_map.Free(x, z) && m_map.SegmentFree(state.x, state.z, x, z, OwnSpot))
            {
                state.targetX = x;
                state.targetZ = z;
                state.hasTarget = true;
                return;
            }
        }
        state.pause = 1 + Rand() * 2;
    }

    FigurePose FigureWalkers::Place(const std::string& id, float homeX, float homeY, float homeZ, bool mobile, const FigureBounds& bounds)
    {
        State& state = m_states[id];
        if (state.stamp == m_pass && m_pass != 0)
        {
            return state.pose;
        }
        const bool fresh = state.stamp == 0 && !state.initialized;
        state.initialized = true;
        state.stamp = m_pass;
        if (fresh)
        {
            state.x = homeX;
            state.y = homeY;
            state.z = homeZ;
            // So they do not all set off at once.
            state.pause = Rand() * 4;
        }
        state.homeX = homeX;
        state.homeZ = homeZ;
        state.grabbable = mobile && m_roaming;
        const auto finish = [&]() {
            state.pose = {state.x, state.y, state.z, state.yaw, state.walking, state.lift};
            state.away = state.held || state.falling || std::hypot(state.x - homeX, state.z - homeZ) > Arrived;
            if (mobile)
            {
                ++m_mobileNow;
            }
            if (state.away)
            {
                ++m_awayNow;
            }
            return state.pose;
        };
        if (state.held)
        {
            // Suspended: it rises, follows the pointer a beat behind and sways a little.
            const float follow = std::min(1.0f, HoldFollow * m_dt);
            state.x += (m_holdX - state.x) * follow;
            state.z += (m_holdZ - state.z) * follow;
            if (m_map.Valid() && m_map.Free(state.x, state.z))
            {
                state.surface = m_map.HeightAt(state.x, state.z);
            }
            state.lift += (HoldHeight - state.lift) * std::min(1.0f, HoldRise * m_dt);
            const float sway = HoldSway * std::sin(m_last * 2 * Pi * SwayHertz);
            state.y = state.surface + state.lift + sway;
            state.walking = false;
            state.pause = SettleRest;
            return finish();
        }
        if (state.falling)
        {
            const float glide = std::min(1.0f, GlideToLanding * m_dt);
            state.x += (state.landX - state.x) * glide;
            state.z += (state.landZ - state.z) * glide;
            state.fallSpeed -= Gravity * m_dt;
            state.y += state.fallSpeed * m_dt;
            const float ground = GroundAt(state, state.landX, state.landZ);
            state.surface = ground;
            if (state.y <= ground && state.fallSpeed < 0)
            {
                state.y = ground;
                if (state.fallSpeed < BounceBelow)
                {
                    state.fallSpeed = -state.fallSpeed * BounceKeeps;
                }
                else
                {
                    state.falling = false;
                    state.fallSpeed = 0;
                    state.x = state.landX;
                    state.z = state.landZ;
                    state.pause = SettleRest + Rand();
                }
            }
            state.lift = std::max(0.0f, state.y - ground);
            state.walking = false;
            return finish();
        }
        state.lift = 0;
        if (!m_roaming || !mobile)
        {
            state.x = homeX;
            state.y = homeY;
            state.z = homeZ;
            state.hasTarget = false;
            state.walking = false;
            state.yaw = 0;
            return finish();
        }
        float speed = WalkSpeed;
        float turn = WalkTurn;
        float goalX = state.targetX;
        float goalZ = state.targetZ;
        bool moving = false;
        if (m_recall)
        {
            state.hasTarget = false;
            state.pause = 0;
            goalX = homeX;
            goalZ = homeZ;
            speed = RunSpeed;
            turn = RunTurn;
            moving = std::hypot(goalX - state.x, goalZ - state.z) > Arrived;
        }
        else
        {
            if (state.pause > 0)
            {
                state.pause -= m_dt;
            }
            else
            {
                if (!state.hasTarget && m_map.Valid())
                {
                    PickTarget(state, bounds);
                }
                moving = state.hasTarget;
            }
            goalX = state.targetX;
            goalZ = state.targetZ;
        }
        state.walking = false;
        if (moving)
        {
            const float dx = goalX - state.x;
            const float dz = goalZ - state.z;
            const float distance = std::hypot(dx, dz);
            const float wanted = std::atan2(dx, dz);
            const float off = Wrap(wanted - state.yaw);
            const float maxTurn = turn * m_dt;
            state.yaw = Wrap(state.yaw + std::clamp(off, -maxTurn, maxTurn));
            // It walks once it faces its way, so it does not slide sideways.
            if (std::fabs(off) < 0.9f || m_recall)
            {
                const float step = std::min(distance, speed * m_dt);
                const float nx = state.x + dx / distance * step;
                const float nz = state.z + dz / distance * step;
                const bool inside = !bounds.set || (nx >= bounds.minX && nx <= bounds.maxX && nz >= bounds.minZ && nz <= bounds.maxZ);
                if (m_recall || (inside && (m_map.Free(nx, nz) || std::hypot(nx - homeX, nz - homeZ) < OwnSpot)))
                {
                    state.x = nx;
                    state.z = nz;
                    state.walking = m_dt > 0;
                }
                else
                {
                    // The way was shut since the target was picked.
                    state.hasTarget = false;
                    state.pause = 0.5f;
                }
                if (std::hypot(goalX - state.x, goalZ - state.z) <= Arrived)
                {
                    if (m_recall)
                    {
                        state.x = homeX;
                        state.z = homeZ;
                    }
                    state.hasTarget = false;
                    state.pause = 1 + Rand() * 3;
                    state.walking = false;
                }
            }
            else
            {
                state.walking = false;
            }
        }
        // Home again, it turns to face forward as it stood.
        if (m_recall && !moving)
        {
            const float maxTurn = turn * m_dt;
            state.yaw = Wrap(state.yaw + std::clamp(Wrap(-state.yaw), -maxTurn, maxTurn));
        }
        // Up and down onto a pad, not at once; home is home's height.
        float surface = m_map.Valid() && m_map.Free(state.x, state.z) ? m_map.HeightAt(state.x, state.z) : state.y;
        if (std::hypot(state.x - homeX, state.z - homeZ) <= Arrived)
        {
            surface = homeY;
        }
        state.y += (surface - state.y) * std::min(1.0f, Lift * m_dt);
        if (std::fabs(surface - state.y) < 0.002f)
        {
            state.y = surface;
        }
        return finish();
    }
}
