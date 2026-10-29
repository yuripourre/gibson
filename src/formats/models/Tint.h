#pragma once

#include "FileFormat.h"
#include "Theme.h"

#include <cstdint>

namespace Gibson
{
    // A model's colors in both themes, as 0xRRGGBB.
    struct Tint
    {
        uint32_t bodyLight, bodyDark;
        uint32_t accentLight{0xe8c870}, accentDark{0xe0c06a};

        FormatColors For(bool dark) const
        {
            return {Hex(dark ? bodyDark : bodyLight), Hex(dark ? accentDark : accentLight)};
        }
    };

    // A model colored by a Tint; subclasses give the shape.
    class TintedModel : public FormatModel
    {
    public:
        explicit TintedModel(Tint tint)
            : m_tint{tint}
        {
        }
        FormatColors Colors(bool dark) const override { return m_tint.For(dark); }

    private:
        Tint m_tint;
    };
}
