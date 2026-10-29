#pragma once

#include <cstddef>
#include <vector>

namespace Gibson
{
    // How each entry is moving: lifted and lit when hovered or selected, and
    // growing in when it appears. Values ease toward their targets.
    class EntryAnimations
    {
    public:
        static constexpr float HoverLift = 0.07f;
        static constexpr float SelectLift = 0.14f;
        static constexpr float HoverGlow = 0.12f;
        static constexpr float SelectGlow = 0.2f;

        struct Anim
        {
            float lift{}, liftTarget{};
            float glow{}, glowTarget{};
            // 0 when it has just appeared, 1 once grown in.
            float appear{1};
        };

        // `count` entries at rest, nothing hovered or selected.
        void Reset(size_t count);
        // Starts entry `index` growing in from nothing.
        void Appear(size_t index);
        // Moves the hover and selection; -1 for none.
        void SetHighlight(int hovered, int selected);
        int Hovered() const { return m_hovered; }
        int Selected() const { return m_selected; }

        // Eases every moving entry by `seconds`; returns the ones that moved.
        std::vector<size_t> Step(float seconds);

        const Anim& operator[](size_t index) const { return m_anims[index]; }
        size_t Size() const { return m_anims.size(); }
        // How grown in it is, with a slight overshoot so new blocks pop into place.
        float Grown(size_t index) const { return EaseOutBack(m_anims[index].appear); }

        static float EaseOutBack(float t);

    private:
        std::vector<Anim> m_anims;
        int m_hovered{-1};
        int m_selected{-1};
    };
}
