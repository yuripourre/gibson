#pragma once

#include "EntryAnimations.h"
#include "Layout.h"
#include "SceneLabels.h"
#include "VecMath.h"

#include <optional>

namespace Gibson
{
    // The nearest entry the ray hits (entries still growing in cannot be
    // hit), or -1.
    int PickEntry(const Layout& layout, const EntryAnimations& anims, const Ray& ray);
    // Where the ray meets the floor, if it does.
    std::optional<Vec3> PickFloor(const Ray& ray);
    // The breadcrumb segment under the ray, or -1.
    int PickCrumb(const CrumbBar& crumbs, const Ray& ray);
    // Where a hover card should point: the top center of the (lifted) block.
    Vec3 AnchorOf(const Layout& layout, const EntryAnimations& anims, int index);
}
