#include "BlockWriter.h"

#include "Theme.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float PageLighten = 0.28f;
        // How far a missing file's block fades toward the floor.
        constexpr float MissingFade = 0.6f;
        // How much a screen shines by its own light.
        constexpr float ScreenGlow = 0.35f;
    }

    void BlockWriter::Write(const Item& item, const Entry& entry, const EntryAnimations::Anim& anim, bool dark, BlockInstance* out) const
    {
        const FormatColors colors = m_formats.Of(entry).model->Colors(dark);
        Vec3 body = colors.body;
        Vec3 accent = colors.accent;
        Vec3 casing = PaletteFor(dark).casing;
        if (entry.missing)
        {
            const Vec3 floor = PaletteFor(dark).floor;
            body = Lerp(body, floor, MissingFade);
            accent = Lerp(accent, floor, MissingFade);
            casing = Lerp(casing, floor, MissingFade);
        }
        const float grown = EntryAnimations::EaseOutBack(anim.appear);
        for (int p = 0; p < item.partCount; ++p)
        {
            const Part& part = item.parts[p];
            const Vec3 base = part.style == PartStyle::Accent ? accent : part.style == PartStyle::Casing ? casing : body;
            const float lighten = (part.style == PartStyle::Page ? PageLighten : 0) + anim.glow;
            out[p] = {{item.x + part.dx * grown, (part.y + anim.lift) * grown, item.z + part.dz * grown},
                {part.width * grown, std::max(0.001f, part.height * grown), part.width * grown},
                {base.x + (1 - base.x) * lighten, base.y + (1 - base.y) * lighten, base.z + (1 - base.z) * lighten},
                part.style == PartStyle::Screen && !entry.missing ? ScreenGlow : 0};
        }
    }
}
