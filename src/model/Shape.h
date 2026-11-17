#pragma once

// The pieces an entry's 3D model is made of.

#include <algorithm>
#include <array>

namespace Gibson
{
    enum class PartStyle
    {
        Body,
        // A folder's page: the body color, lightened.
        Page,
        // The format's accent color.
        Accent,
        // The theme's dark body, the same for every format.
        Casing,
        // A plate on a casing: the body color, shining a little by its own light.
        Screen,
    };

    // A block or one of a folder's "pages". The unit block spans x/z in
    // [-0.5, 0.5] and y in [0, 1]; parts scale it and sit `dx`/`dz` off the
    // entry's center.
    struct Part
    {
        float width;
        float height;
        float y;
        PartStyle style{PartStyle::Body};
        float dx{};
        float dz{};
    };

    // An entry's 3D model, centered on the origin: up to MaxParts blocks.
    struct Shape
    {
        static constexpr int MaxParts = 5;

        std::array<Part, MaxParts> parts{};
        int partCount{};
        // Height of the highest part's top.
        float top{};
        // Width of the square it stands on (what the layout spaces and picks by).
        float footprint{};

        // Adds a part, if there is room; the footprint follows the first part
        // unless set afterwards.
        bool Add(Part part)
        {
            if (partCount >= MaxParts)
            {
                return false;
            }
            parts[partCount++] = part;
            top = std::max(top, part.y + part.height);
            if (partCount == 1)
            {
                footprint = part.width;
            }
            return true;
        }
    };
}
