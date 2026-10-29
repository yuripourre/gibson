#pragma once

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

    // Small highlight parts, when a format has none of its own: a symlink's
    // tag, the dashed line from a symlink to its target.
    inline Vec3 MarkerColor(bool dark)
    {
        return Hex(dark ? 0xe0c06a : 0xe8c870);
    }

    // What belongs to a running command: its screen, gauges and traces.
    inline Vec3 CommandColor(bool dark)
    {
        return Hex(dark ? 0x7fd6a0 : 0x6cc48f);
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
