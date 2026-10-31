#pragma once

#include "kinds/ObjectKind.h"

#include <memory>

namespace Gibson
{
    std::unique_ptr<ObjectKind> MakePathKind();
    std::unique_ptr<ObjectKind> MakeUrlKind();
    std::unique_ptr<ObjectKind> MakeCommandKind();
    std::unique_ptr<ObjectKind> MakeUnassignedKind();
}
