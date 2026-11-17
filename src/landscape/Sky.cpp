#include "Sky.h"

#include "Theme.h"

namespace Gibson
{
    SkyColors SkyFor(bool dark, float memory, float swap, float pressure)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        Vec3 horizon = Pressure(palette.background, signals, memory);
        horizon = Lerp(horizon, signals.haze, swap * 0.5f);
        const Vec3 calmTop = dark ? Hex(0x040c26) : Hex(0xc9d9f2);
        Vec3 zenith = Lerp(horizon, calmTop, 0.65f);
        zenith = zenith * (1 - 0.45f * pressure);
        horizon = horizon * (1 - 0.15f * pressure);
        return {horizon, zenith};
    }
}
