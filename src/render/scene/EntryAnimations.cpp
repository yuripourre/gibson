#include "EntryAnimations.h"

#include <cmath>

namespace Gibson
{
    namespace
    {
        // Exponential smoothing rate (per second).
        constexpr float EaseRate = 14;

        float Approach(float value, float target, float blend)
        {
            const float next = value + (target - value) * blend;
            return std::fabs(target - next) < 0.0005f ? target : next;
        }
    }

    float EntryAnimations::EaseOutBack(float t)
    {
        if (t >= 1)
        {
            return 1;
        }
        constexpr float c1 = 1.4f;
        constexpr float c3 = c1 + 1;
        return 1 + c3 * std::pow(t - 1, 3.0f) + c1 * std::pow(t - 1, 2.0f);
    }

    void EntryAnimations::Reset(size_t count)
    {
        m_anims.assign(count, Anim{});
        m_hovered = m_selected = -1;
    }

    void EntryAnimations::Appear(size_t index)
    {
        if (index < m_anims.size())
        {
            m_anims[index].appear = 0;
        }
    }

    void EntryAnimations::SetHighlight(int hovered, int selected)
    {
        const int touched[] = {m_hovered, m_selected, hovered, selected};
        m_hovered = hovered;
        m_selected = selected;
        for (int index : touched)
        {
            if (index < 0 || index >= static_cast<int>(m_anims.size()))
            {
                continue;
            }
            const bool isSelected = index == m_selected;
            const bool isHovered = index == m_hovered;
            m_anims[index].liftTarget = isSelected ? SelectLift : isHovered ? HoverLift : 0;
            m_anims[index].glowTarget = isSelected ? SelectGlow : isHovered ? HoverGlow : 0;
        }
    }

    std::vector<size_t> EntryAnimations::Step(float seconds)
    {
        const float blend = 1 - std::exp(-EaseRate * seconds);
        std::vector<size_t> moved;
        for (size_t i = 0; i < m_anims.size(); ++i)
        {
            Anim& a = m_anims[i];
            if (a.lift == a.liftTarget && a.glow == a.glowTarget && a.appear == 1)
            {
                continue;
            }
            a.lift = Approach(a.lift, a.liftTarget, blend);
            a.glow = Approach(a.glow, a.glowTarget, blend);
            a.appear = Approach(a.appear, 1, blend * 0.7f);
            moved.push_back(i);
        }
        return moved;
    }
}
