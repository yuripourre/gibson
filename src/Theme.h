#pragma once

#include "FsService.h"
#include "math.h"

#include <cstdint>

namespace Gibson
{
    // Minimal, soft palette. Each kind of file gets a muted pastel; the dark
    // variants are a touch deeper so blocks don't glow against the charcoal floor.

    constexpr Vec3 Hex(uint32_t rgb)
    {
        return {((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f};
    }

    struct Palette
    {
        Vec3 background;
        Vec3 floor;
        Vec3 text;
        Vec3 subtext;
        Vec3 separator;
        Vec3 hemiGround;
        float shadowStrength;
    };

    constexpr Palette DarkPalette{
        Hex(0x1c1d20), Hex(0x24262a), Hex(0xe6e4e0), Hex(0x8f9197), Hex(0x5f6268), Hex(0x3a3c42), 0.55f};
    constexpr Palette LightPalette{
        Hex(0xf2efe9), Hex(0xe8e4dc), Hex(0x45433f), Hex(0x8f8c84), Hex(0xb3afa6), Hex(0xbdb8ae), 0.32f};

    inline const Palette& PaletteFor(bool dark)
    {
        return dark ? DarkPalette : LightPalette;
    }

    inline Vec3 KindColor(Kind kind, bool dark)
    {
        struct Pair
        {
            uint32_t light, dark;
        };
        static constexpr Pair colors[] = {
            {0x8fb0e6, 0x7c9bd0}, // folder
            {0xf2a6b5, 0xd98e9c}, // image
            {0xc2a5ec, 0xa98fd4}, // video
            {0xf5c58c, 0xdcae78}, // audio
            {0xa6d9b6, 0x8dc29d}, // document
            {0x99d3dc, 0x80bcc5}, // code
            {0xe6d08c, 0xcbb878}, // archive
            {0xb7c2f2, 0x9ca8dc}, // app
            {0xd2cdc5, 0xaaa59e}, // other
        };
        const Pair& pair = colors[static_cast<int>(kind)];
        return Hex(dark ? pair.dark : pair.light);
    }
}
