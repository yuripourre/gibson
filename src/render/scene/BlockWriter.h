#pragma once

#include "EntryAnimations.h"
#include "FormatRegistry.h"
#include "Instances.h"
#include "Layout.h"

namespace Gibson
{
    // An entry's blocks as GPU instances: its shape where the layout put it,
    // in its format's colors (faded when its file is missing), lifted, lit
    // and grown as its animation says.
    class BlockWriter
    {
    public:
        // Formats must outlive the writer.
        explicit BlockWriter(const FormatRegistry& formats)
            : m_formats{formats}
        {
        }

        // Writes `item.partCount` instances starting at `out`.
        void Write(const Item& item, const Entry& entry, const EntryAnimations::Anim& anim, bool dark, BlockInstance* out) const;

    private:
        const FormatRegistry& m_formats;
    };
}
