#include "Signs.h"

#include <algorithm>
#include <numeric>

namespace Gibson
{
    namespace
    {
        // Signs reach life size at this distance and stop growing at MaxScale.
        constexpr float ScaleDistance = 9;
        constexpr float MaxScale = 4;
        // Space between stacked signs, in sign heights.
        constexpr float StackGap = 0.08f;

        bool Overlaps(const ScreenRect& a, const ScreenRect& b)
        {
            return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
        }
    }

    std::vector<float> Declutter(const std::vector<ScreenRect>& rects, float gap)
    {
        std::vector<float> shifts(rects.size(), 0);
        std::vector<ScreenRect> placed;
        placed.reserve(rects.size());
        for (size_t i = 0; i < rects.size(); ++i)
        {
            ScreenRect rect = rects[i];
            // Each move clears one rect for good (the shift only grows), so
            // this ends after at most one pass per placed rect.
            for (bool moved = true; moved;)
            {
                moved = false;
                for (const ScreenRect& other : placed)
                {
                    if (Overlaps(rect, other))
                    {
                        const float step = other.y1 + gap - rect.y0;
                        rect.y0 += step;
                        rect.y1 += step;
                        shifts[i] += step;
                        moved = true;
                    }
                }
            }
            placed.push_back(rect);
        }
        return shifts;
    }

    float SignScale(float distance)
    {
        return std::clamp(distance / ScaleDistance, 1.0f, MaxScale);
    }

    std::vector<QuadInstance> LayoutSigns(const std::vector<Sign>& signs, const Mat4& viewProj, Vec3 eye, Vec3 right, Vec3 up)
    {
        // The nearest signs claim their spot first.
        std::vector<size_t> order(signs.size());
        std::iota(order.begin(), order.end(), size_t{0});
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return Length(signs[a].base - eye) < Length(signs[b].base - eye);
        });

        const Vec3 forward = Cross(up, right);
        std::vector<ScreenRect> rects;
        std::vector<float> heights;
        rects.reserve(signs.size());
        for (size_t i : order)
        {
            const Sign& sign = signs[i];
            if (Dot(sign.base - eye, forward) <= 0)
            {
                // Behind the camera: off screen, in nobody's way.
                rects.push_back({-1e9f, -1e9f, -1e9f, -1e9f});
                heights.push_back(1);
                continue;
            }
            const float scale = SignScale(Length(sign.base - eye));
            const Vec3 halfWidth = right * (sign.width * scale / 2);
            const Vec3 top = sign.base + up * (sign.height * scale);
            const Vec3 a = viewProj.Project(sign.base - halfWidth);
            const Vec3 b = viewProj.Project(sign.base + halfWidth);
            const Vec3 c = viewProj.Project(top);
            rects.push_back({std::min(a.x, b.x), std::min(a.y, c.y), std::max(a.x, b.x), std::max(a.y, c.y)});
            heights.push_back(std::max(1e-6f, rects.back().y1 - rects.back().y0));
        }
        float gap = 0;
        for (size_t k = 0; k < rects.size(); ++k)
        {
            if (rects[k].x0 > -1e8f)
            {
                gap = std::max(gap, heights[k] * StackGap);
            }
        }
        const std::vector<float> shifts = Declutter(rects, gap);

        std::vector<QuadInstance> quads(signs.size());
        for (size_t k = 0; k < order.size(); ++k)
        {
            const Sign& sign = signs[order[k]];
            const float scale = SignScale(Length(sign.base - eye));
            const float w = sign.width * scale, h = sign.height * scale;
            // A screen shift becomes a world lift in proportion to the sign's own height.
            const float lift = shifts[k] / heights[k] * h;
            const Vec3 center = sign.base + up * (lift + h / 2);
            const Vec3 u = right * (w / 2), v = up * (h / 2);
            QuadInstance& quad = quads[order[k]];
            quad = {{center.x, center.y, center.z}, {u.x, u.y, u.z}, {v.x, v.y, v.z}, {}, {}};
            std::copy(std::begin(sign.uv), std::end(sign.uv), quad.uv);
            std::copy(std::begin(sign.color), std::end(sign.color), quad.color);
        }
        return quads;
    }
}
