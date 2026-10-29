#pragma once

// The pieces an entry's 3D model is made of.

namespace Gibson
{
    enum class PartStyle
    {
        Body,
        // A folder's page: the body color, lightened.
        Page,
        // The kind's accent color.
        Accent,
    };

    // A block or one of a folder's "pages". The unit block spans x/z in
    // [-0.5, 0.5] and y in [0, 1]; parts scale it and sit `dx`/`dz` off the
    // item's center.
    struct Part
    {
        float width;
        float height;
        float y;
        PartStyle style{PartStyle::Body};
        float dx{};
        float dz{};
    };
}
