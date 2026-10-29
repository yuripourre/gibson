#pragma once

#include "FsService.h"
#include "math.h"

#include <cmath>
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
            {0xc9d4dc, 0x9aa6b0}, // link (the pylon)
            {0x4a4d55, 0x4a4e57}, // command (the monolith)
        };
        const Pair& pair = colors[static_cast<int>(kind)];
        return Hex(dark ? pair.dark : pair.light);
    }

    // Small highlight parts: a link's globe, a command's screen cap, a
    // symlink's tag.
    inline Vec3 AccentColor(Kind kind, bool dark)
    {
        switch (kind)
        {
            case Kind::Link:
                return Hex(dark ? 0x6fb8d9 : 0x7cc4e4);
            case Kind::Command:
                return Hex(dark ? 0x7fd6a0 : 0x6cc48f);
            default:
                return Hex(dark ? 0xe0c06a : 0xe8c870);
        }
    }

    // Live-system colors, shared by the sky, the obelisk, the river and the
    // circuit traces. `calm` is the theme's own background.
    struct Signals
    {
        Vec3 warn;
        Vec3 alert;
        Vec3 ok;
        Vec3 down;
        Vec3 up;
        Vec3 trace;
        Vec3 haze;
        Vec3 stone;
        // Busy or failing: hot cores, red sparks, failed commands.
        Vec3 hot;
    };

    constexpr Signals DarkSignals{
        Hex(0x6b4c1f), Hex(0x6e2228), Hex(0x7fd6a0), Hex(0x5fb4d8), Hex(0xc78be0), Hex(0x4f8f8a), Hex(0x55575e), Hex(0x3b3e45), Hex(0xe0805a)};
    constexpr Signals LightSignals{
        Hex(0xf2d29c), Hex(0xf0aaa2), Hex(0x5cbf85), Hex(0x5aaed6), Hex(0xb57fd6), Hex(0x6cb0a8), Hex(0xc9c6c0), Hex(0xcfcac2), Hex(0xe5785a)};

    inline const Signals& SignalsFor(bool dark)
    {
        return dark ? DarkSignals : LightSignals;
    }

    // Where `level` (0..1) of something worrying sits between calm, warn and alert.
    inline Vec3 Pressure(Vec3 calm, const Signals& signals, float level)
    {
        if (level <= 0.5f)
        {
            return calm;
        }
        if (level <= 0.8f)
        {
            return Lerp(calm, signals.warn, (level - 0.5f) / 0.3f);
        }
        return Lerp(signals.warn, signals.alert, std::fmin(1.0f, (level - 0.8f) / 0.2f));
    }
}
