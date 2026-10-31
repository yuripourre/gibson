#pragma once

#include "ObjectKindUi.h"

namespace Gibson
{
    // A kind that is only renamed (a file's label, an icon's name).
    std::unique_ptr<ObjectKindUi> MakeLabelKindUi(std::string_view id);
    std::unique_ptr<ObjectKindUi> MakeUrlKindUi();
    std::unique_ptr<ObjectKindUi> MakeCommandKindUi();
}
