#pragma once

#include "VecMath.h"

#include <cmath>
#include <cstdint>

namespace Gibson
{
    // A circuit board, by night and by day. Dark: saturated blocks on a navy
    // floor, cyan traces and rims that glow. Light: the same board on pale ice
    // blue, blue traces and rims, colors a little deeper so they hold on white.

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
        // How much brighter the floor is around what the camera looks at.
        float floorGlow;
        // The dark body of files and processes, under the lit plate that
        // carries their color (as commands have always looked).
        Vec3 casing{};
        // The hexagons drawn faintly on the floor, and how
        // strongly (0: a plain floor).
        Vec3 floorLine{};
        float floorPattern{};
        // A light around the silhouettes of blocks, facing away from the eye.
        Vec3 rimLight{};
        float rimStrength{};
        // How much light a lit block casts on the floor around it, per unit of
        // its emissive.
        float glowStrength{0.16f};
        // Glows, traces and packets add their light instead of covering what is
        // under them, and lit cores run toward white: on a dark floor this reads
        // as neon, on a light one it would only wash out.
        bool additiveLight{};
    };

    constexpr Palette DarkPalette{
        .background = Hex(0x081a4a),
        .floor = Hex(0x0c2766),
        .text = Hex(0xe6e4e0),
        .subtext = Hex(0x9aa8c8),
        .separator = Hex(0x3f5590),
        .hemiGround = Hex(0x1a3a80),
        .shadowStrength = 0.6f,
        .floorGlow = 0.28f,
        .casing = Hex(0x2a3242),
        .floorLine = Hex(0x3a6ad8),
        .floorPattern = 1.0f,
        .rimLight = Hex(0x48c8ff),
        .rimStrength = 0.35f,
        .glowStrength = 0.3f,
        .additiveLight = true,
    };
    constexpr Palette LightPalette{
        .background = Hex(0xcddcf2),
        .floor = Hex(0xd8e5f7),
        .text = Hex(0x1b2a4a),
        .subtext = Hex(0x46567a),
        .separator = Hex(0xa3b6d6),
        .hemiGround = Hex(0xb9cbe6),
        .shadowStrength = 0.3f,
        .floorGlow = 0.035f,
        .casing = Hex(0x3a4458),
        .floorLine = Hex(0x6f96dc),
        .floorPattern = 1.0f,
        .rimLight = Hex(0xffffff),
        .rimStrength = 0.25f,
        .glowStrength = 0.22f,
    };

    inline const Palette& PaletteFor(bool dark)
    {
        return dark ? DarkPalette : LightPalette;
    }

    // Small highlight parts, when a format has none of its own: a symlink's
    // tag, the dashed line from a symlink to its target.
    inline Vec3 MarkerColor(bool dark)
    {
        return Hex(dark ? 0xffd84a : 0xf2b82e);
    }

    // What belongs to a running command: its screen, gauges and traces.
    inline Vec3 CommandColor(bool dark)
    {
        return Hex(dark ? 0x3ee08a : 0x2fb872);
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
        Hex(0x6b4c1f), Hex(0x6e2228), Hex(0x3ee08a), Hex(0x4f8dff), Hex(0xe05cff), Hex(0x3fe6ff), Hex(0x16357a), Hex(0x2a3242), Hex(0xff9a3c)};
    constexpr Signals LightSignals{
        Hex(0xf2d29c), Hex(0xf0aaa2), Hex(0x2fb872), Hex(0x3d8bfd), Hex(0xb04fe0), Hex(0x1fa8e0), Hex(0xc2d4ef), Hex(0xe9eff8), Hex(0xf07a2a)};

    inline const Signals& SignalsFor(bool dark)
    {
        return dark ? DarkSignals : LightSignals;
    }

    // The signals as text. The tints above suit a sky or a surface, but many
    // are too close to the floor to read; these keep at least 4:1 against it
    // (`muted`, for what is meant to recede, about 3:1) and 3:1 against the
    // stone of a plate, except `muted`, which is never on one.
    struct TextColors
    {
        Vec3 alert;
        Vec3 warn;
        Vec3 ok;
        Vec3 down;
        Vec3 up;
        Vec3 muted;
    };

    constexpr TextColors DarkTextColors{Hex(0xff8a66), Hex(0xffc56a), Hex(0x3ee08a), Hex(0x6fb0ff), Hex(0xe68cff), Hex(0x7f8fb3)};
    constexpr TextColors LightTextColors{Hex(0xb03a22), Hex(0x7a540c), Hex(0x1b7044), Hex(0x1f5fb0), Hex(0x7e3cab), Hex(0x66748f)};

    inline const TextColors& TextColorsFor(bool dark)
    {
        return dark ? DarkTextColors : LightTextColors;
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
