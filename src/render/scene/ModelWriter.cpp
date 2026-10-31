#include "ModelWriter.h"

#include "ModelMesh.h"
#include "Theme.h"

namespace Gibson
{
    namespace
    {
        constexpr float MissingFade = 0.6f;
    }

    void ModelWriter::Write(const Item& item, const Entry& entry, const EntryAnimations::Anim& anim, bool dark, ModelInstance* out) const
    {
        const FormatColors colors = m_formats.Of(entry).model->Colors(dark);
        Vec3 tint = colors.body;
        if (entry.missing)
        {
            const Vec3 floor = PaletteFor(dark).floor;
            tint = Lerp(tint, floor, MissingFade);
        }
        if (entry.mesh && entry.mesh->colored)
        {
            tint = {1, 1, 1};
        }
        const float grown = EntryAnimations::EaseOutBack(anim.appear);
        *out = {{item.x, anim.lift * grown, item.z}, grown, {tint.x, tint.y, tint.z}, anim.glow};
    }
}
