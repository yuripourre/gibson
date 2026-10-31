#include "ScenePicker.h"

#include <cmath>

namespace Gibson
{
    int PickEntry(const Layout& layout, const EntryAnimations& anims, const Ray& ray)
    {
        int best = -1;
        float bestT = 1e30f;
        for (const Item& item : layout.items)
        {
            const EntryAnimations::Anim& anim = anims[static_cast<size_t>(item.index)];
            if (anim.appear < 0.5f)
            {
                continue;
            }
            const float half = item.footprint / 2;
            const float t = IntersectBox(ray, {item.x - half, 0, item.z - half}, {item.x + half, item.top + anim.lift, item.z + half});
            if (t >= 0 && t < bestT)
            {
                bestT = t;
                best = item.index;
            }
        }
        return best;
    }

    std::optional<Vec3> PickFloor(const Ray& ray)
    {
        if (std::fabs(ray.direction.y) < 1e-6f)
        {
            return std::nullopt;
        }
        const float t = -ray.origin.y / ray.direction.y;
        if (t < 0)
        {
            return std::nullopt;
        }
        return ray.origin + ray.direction * t;
    }

    int PickCrumb(const CrumbBar& crumbs, const Ray& ray)
    {
        if (crumbs.segments.empty() || std::fabs(ray.direction.y) < 1e-6f)
        {
            return -1;
        }
        const float t = (SceneLabels::TextLift - ray.origin.y) / ray.direction.y;
        if (t < 0)
        {
            return -1;
        }
        const Vec3 hit = ray.origin + ray.direction * t;
        if (std::fabs(hit.z - crumbs.z) > crumbs.halfHeight)
        {
            return -1;
        }
        for (size_t i = 0; i < crumbs.segments.size(); ++i)
        {
            if (hit.x >= crumbs.segments[i].first && hit.x <= crumbs.segments[i].second)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    Vec3 AnchorOf(const Layout& layout, const EntryAnimations& anims, int index)
    {
        const Item* item = LayoutItemFor(layout, index);
        if (item == nullptr)
        {
            return {};
        }
        return {item->x, item->top + anims[static_cast<size_t>(index)].lift, item->z};
    }
}
