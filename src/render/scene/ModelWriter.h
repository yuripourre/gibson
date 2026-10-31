#pragma once

#include "EntryAnimations.h"
#include "FormatRegistry.h"
#include "Instances.h"
#include "Layout.h"

namespace Gibson
{
    class ModelWriter
    {
    public:
        explicit ModelWriter(const FormatRegistry& formats)
            : m_formats{formats}
        {
        }

        void Write(const Item& item, const Entry& entry, const EntryAnimations::Anim& anim, bool dark, ModelInstance* out) const;

    private:
        const FormatRegistry& m_formats;
    };
}
