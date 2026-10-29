#include "Scene.h"

#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float HoverLift = 0.07f;
        constexpr float SelectLift = 0.14f;
        constexpr float HoverGlow = 0.12f;
        constexpr float SelectGlow = 0.2f;
        constexpr float PageLighten = 0.28f;
        // How far a missing file's block fades toward the floor.
        constexpr float MissingFade = 0.6f;
        // Exponential smoothing rate for lift/glow/appear (per second).
        constexpr float EaseRate = 14;
        constexpr float ThumbInset = 0.86f;

        constexpr float LabelFontPx = 32;
        constexpr int LabelMaxPx = 300;
        constexpr float LabelHeight = 0.3f;
        constexpr float LabelGap = 0.36f;
        constexpr float CrumbFontPx = 44;
        constexpr float CrumbHeight = 0.5f;
        constexpr float TextLift = 0.012f;
        // Room for growing in past full size (EaseOutBack) around an entry's box.
        constexpr float CullMargin = 0.4f;

        // Slight overshoot so new blocks "pop" into place.
        float EaseOutBack(float t)
        {
            if (t >= 1)
            {
                return 1;
            }
            constexpr float c1 = 1.4f;
            constexpr float c3 = c1 + 1;
            return 1 + c3 * std::pow(t - 1, 3.0f) + c1 * std::pow(t - 1, 2.0f);
        }

        float Approach(float value, float target, float blend)
        {
            const float next = value + (target - value) * blend;
            return std::fabs(target - next) < 0.0005f ? target : next;
        }

        QuadInstance FlatQuad(float cx, float cz, float y, float w, float h, const AtlasRect& r, int atlasW, int atlasH, Vec3 color)
        {
            return {{cx, y, cz}, {w / 2, 0, 0}, {0, 0, -h / 2},
                {static_cast<float>(r.x) / atlasW, static_cast<float>(r.y) / atlasH,
                    static_cast<float>(r.x + r.w) / atlasW, static_cast<float>(r.y + r.h) / atlasH},
                {color.x, color.y, color.z, 1}};
        }
    }

    std::set<std::string> AppearingUris(const std::vector<Entry>& previous, const std::vector<Entry>& next)
    {
        std::set<std::string> before;
        for (const Entry& entry : previous)
        {
            before.insert(entry.uri);
        }
        std::set<std::string> appearing;
        for (const Entry& entry : next)
        {
            if (!before.count(entry.uri))
            {
                appearing.insert(entry.uri);
            }
        }
        return appearing;
    }

    void Scene::SetEntries(std::vector<Entry> entries, const std::set<std::string>& appearingUris, bool allAppear,
        const Layout* placed)
    {
        m_entries = std::move(entries);
        m_layout = placed ? *placed : ComputeLayout(m_entries, m_formats);
        m_hovered = m_selected = -1;
        m_thumbs.clear();
        m_textRects.clear();
        m_text.clear();
        m_crumbRanges.clear();

        m_anims.assign(m_entries.size(), Anim{});
        m_firstInstance.resize(m_entries.size());
        int instances = 0;
        for (const Item& item : m_layout.items)
        {
            m_firstInstance[item.index] = instances;
            instances += item.partCount;
            if (allAppear || appearingUris.count(m_entries[item.index].uri))
            {
                m_anims[item.index].appear = 0;
            }
        }
        m_blocks.assign(instances, BlockInstance{});
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            WriteBlocks(static_cast<int>(i), nullptr);
        }

        // A grid row's blocks lie next to each other, so a row is one range;
        // placed entries (no grid) get one each.
        m_ranges.clear();
        m_rangeOf.assign(m_entries.size(), -1);
        const bool grid = m_layout.cols > 0;
        int lastRow = -1;
        for (const Item& item : m_layout.items)
        {
            const InstanceRange box = ItemRange(item);
            InstanceRange* last = m_ranges.empty() ? nullptr : &m_ranges.back();
            if (grid && last && item.row == lastRow && last->first + last->count == box.first)
            {
                last->min = {std::min(last->min.x, box.min.x), std::min(last->min.y, box.min.y), std::min(last->min.z, box.min.z)};
                last->max = {std::max(last->max.x, box.max.x), std::max(last->max.y, box.max.y), std::max(last->max.z, box.max.z)};
                last->count += box.count;
            }
            else
            {
                m_ranges.push_back(box);
            }
            m_rangeOf[item.index] = static_cast<int>(m_ranges.size()) - 1;
            lastRow = item.row;
        }
    }

    InstanceRange Scene::ItemRange(const Item& item) const
    {
        const float half = item.footprint / 2 + CullMargin;
        return {{item.x - half, -CullMargin, item.z - half}, {item.x + half, item.top + SelectLift + CullMargin, item.z + half},
            static_cast<uint32_t>(m_firstInstance[item.index]), static_cast<uint32_t>(item.partCount)};
    }

    void Scene::SetTheme(bool dark)
    {
        m_dark = dark;
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            WriteBlocks(static_cast<int>(i), nullptr);
        }
        // Text is coverage tinted per quad, so a theme change needs no re-raster.
        m_text = BuildText();
    }

    int Scene::IndexOf(const std::string& uri) const
    {
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            if (m_entries[i].uri == uri)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void Scene::SetHighlight(int hovered, int selected)
    {
        const int touched[] = {m_hovered, m_selected, hovered, selected};
        m_hovered = hovered;
        m_selected = selected;
        for (int index : touched)
        {
            if (index < 0 || index >= static_cast<int>(m_anims.size()))
            {
                continue;
            }
            const bool isSelected = index == m_selected;
            const bool isHovered = index == m_hovered;
            m_anims[index].liftTarget = isSelected ? SelectLift : isHovered ? HoverLift : 0;
            m_anims[index].glowTarget = isSelected ? SelectGlow : isHovered ? HoverGlow : 0;
        }
    }

    void Scene::WriteBlocks(int index, GlRenderer* renderer)
    {
        const Item& item = m_layout.items[index];
        const Anim& anim = m_anims[index];
        const Entry& entry = m_entries[index];
        const FormatColors colors = m_formats.Of(entry).model->Colors(m_dark);
        Vec3 body = colors.body;
        Vec3 accent = colors.accent;
        if (entry.missing)
        {
            const Vec3 floor = PaletteFor(m_dark).floor;
            body = Lerp(body, floor, MissingFade);
            accent = Lerp(accent, floor, MissingFade);
        }
        const float appear = EaseOutBack(anim.appear);

        for (int p = 0; p < item.partCount; ++p)
        {
            const Part& part = item.parts[p];
            const Vec3 base = part.style == PartStyle::Accent ? accent : body;
            const float lighten = (part.style == PartStyle::Page ? PageLighten : 0) + anim.glow;
            BlockInstance& block = m_blocks[m_firstInstance[index] + p];
            block = {{item.x + part.dx * appear, (part.y + anim.lift) * appear, item.z + part.dz * appear},
                {part.width * appear, std::max(0.001f, part.height * appear), part.width * appear},
                {base.x + (1 - base.x) * lighten, base.y + (1 - base.y) * lighten, base.z + (1 - base.z) * lighten}};
            if (renderer)
            {
                renderer->UpdateBlock(m_firstInstance[index] + p, block);
            }
        }
    }

    std::vector<ShadowInstance> Scene::BuildShadows() const
    {
        // Shadows fall away from the sun, longer and softer for taller blocks.
        const Vec3 sun = SunDirection();
        const float dx = -sun.x / sun.y;
        const float dz = -sun.z / sun.y;

        std::vector<ShadowInstance> shadows;
        shadows.reserve(m_layout.items.size());
        for (const Item& item : m_layout.items)
        {
            const Anim& anim = m_anims[item.index];
            const float appear = EaseOutBack(anim.appear);
            if (appear <= 0.01f)
            {
                continue;
            }
            const float height = (item.top + anim.lift) * appear;
            const float reach = height * 0.3f;
            const float half = item.footprint / 2 * appear;
            shadows.push_back({{item.x + dx * reach, item.z + dz * reach},
                {half, half},
                item.footprint * 0.16f * appear,
                std::min(1.0f, 0.55f + height * 0.12f),
                0.18f + height * 0.18f});
        }
        return shadows;
    }

    std::vector<QuadInstance> Scene::BuildThumbQuads() const
    {
        std::vector<QuadInstance> quads;
        quads.reserve(m_thumbs.size());
        for (const Thumb& thumb : m_thumbs)
        {
            const Item& item = m_layout.items[thumb.entry];
            const Anim& anim = m_anims[thumb.entry];
            const float appear = EaseOutBack(anim.appear);
            // Keep the image's aspect ratio inside the square top.
            const float size = item.footprint * ThumbInset * appear;
            const float w = thumb.aspect >= 1 ? size : size * thumb.aspect;
            const float h = thumb.aspect >= 1 ? size / thumb.aspect : size;
            quads.push_back({{item.x, (item.top + anim.lift) * appear + 0.004f, item.z}, {w / 2, 0, 0}, {0, 0, -h / 2},
                {thumb.u0, thumb.v0, thumb.u1, thumb.v1}, {1, 1, 1, 1}});
        }
        return quads;
    }

    std::vector<TextRequest> Scene::TextRequests(const std::vector<std::string>& crumbs, const std::string& emptyNote) const
    {
        std::vector<TextRequest> requests;
        requests.reserve(m_entries.size() + crumbs.size() + 2);
        if (m_entries.empty())
        {
            requests.push_back({emptyNote, LabelFontPx, false, 0});
        }
        for (const Entry& entry : m_entries)
        {
            requests.push_back({entry.name, LabelFontPx, false, LabelMaxPx});
        }
        for (size_t i = 0; i < crumbs.size(); ++i)
        {
            // The current folder reads as the heading.
            requests.push_back({crumbs[i], CrumbFontPx, i + 1 == crumbs.size(), 0});
        }
        requests.push_back({"  ›  ", CrumbFontPx, false, 0});
        return requests;
    }

    std::vector<QuadInstance> Scene::BuildText()
    {
        std::vector<QuadInstance> quads;
        m_crumbRanges.clear();
        const size_t labelCount = m_entries.empty() ? 1 : m_entries.size();
        if (m_textRects.size() != labelCount + m_crumbCount + 1)
        {
            return quads;
        }
        const Palette& palette = PaletteFor(m_dark);
        const int W = m_textWidth, H = m_textHeight;

        if (m_entries.empty())
        {
            const AtlasRect& r = m_textRects[0];
            quads.push_back(FlatQuad(m_layout.centerX, m_layout.centerZ, TextLift, LabelHeight * r.w / r.h, LabelHeight, r, W, H,
                palette.subtext));
        }
        for (const Item& item : m_layout.items)
        {
            const AtlasRect& r = m_textRects[item.index];
            const float w = LabelHeight * r.w / r.h;
            quads.push_back(FlatQuad(item.x, item.z + item.footprint / 2 + LabelGap + LabelHeight / 2, TextLift, w, LabelHeight,
                r, W, H, palette.text));
        }

        // Breadcrumb along the front edge, left-aligned with the grid.
        m_crumbZ = m_layout.centerZ + m_layout.depth / 2 + 0.9f;
        m_crumbHalfHeight = CrumbHeight / 2;
        const AtlasRect& separator = m_textRects.back();
        const float separatorWidth = CrumbHeight * separator.w / separator.h;
        float x = m_layout.centerX - m_layout.width / 2 + 0.2f;
        for (size_t i = 0; i < m_crumbCount; ++i)
        {
            const AtlasRect& r = m_textRects[labelCount + i];
            const float w = CrumbHeight * r.w / r.h;
            quads.push_back(FlatQuad(x + w / 2, m_crumbZ, TextLift, w, CrumbHeight, r, W, H, palette.text));
            m_crumbRanges.push_back({x, x + w});
            x += w;
            if (i + 1 < m_crumbCount)
            {
                quads.push_back(FlatQuad(x + separatorWidth / 2, m_crumbZ, TextLift, separatorWidth, CrumbHeight, separator, W, H,
                    palette.separator));
                x += separatorWidth;
            }
        }
        return quads;
    }

    void Scene::SetTextRects(const TextImage& image, size_t crumbCount, GlRenderer& renderer)
    {
        m_textRects = image.rects;
        m_textWidth = image.width;
        m_textHeight = image.height;
        m_crumbCount = crumbCount;
        m_text = BuildText();
        renderer.SetText(m_text);
    }

    std::vector<ThumbRequest> Scene::ThumbRequests() const
    {
        std::vector<ThumbRequest> requests;
        for (size_t i = 0; i < m_entries.size() && requests.size() < MaxThumbnails; ++i)
        {
            if (!m_entries[i].thumb.empty())
            {
                requests.push_back({static_cast<int>(i), m_entries[i].thumb});
            }
        }
        return requests;
    }

    void Scene::SetThumbTiles(const ThumbImage& image, GlRenderer& renderer)
    {
        m_thumbs.clear();
        for (const auto& tile : image.tiles)
        {
            if (tile.entry < static_cast<int>(m_entries.size()))
            {
                m_thumbs.push_back({tile.entry, tile.u0, tile.v0, tile.u1, tile.v1, tile.aspect});
            }
        }
        renderer.SetThumbs(BuildThumbQuads());
    }

    void Scene::Upload(GlRenderer& renderer)
    {
        renderer.SetBlocks(m_blocks, m_ranges);
        renderer.SetShadows(BuildShadows());
        renderer.SetThumbs(BuildThumbQuads());
        renderer.SetText(m_text);
    }

    bool Scene::Step(float seconds, GlRenderer& renderer)
    {
        const float blend = 1 - std::exp(-EaseRate * seconds);
        bool moving = false;
        bool thumbMoved = false;
        for (size_t i = 0; i < m_anims.size(); ++i)
        {
            Anim& a = m_anims[i];
            if (a.lift == a.liftTarget && a.glow == a.glowTarget && a.appear == 1)
            {
                continue;
            }
            a.lift = Approach(a.lift, a.liftTarget, blend);
            a.glow = Approach(a.glow, a.glowTarget, blend);
            a.appear = Approach(a.appear, 1, blend * 0.7f);
            WriteBlocks(static_cast<int>(i), &renderer);
            moving = true;
            thumbMoved = thumbMoved || !m_entries[i].thumb.empty();
        }
        if (moving)
        {
            renderer.SetShadows(BuildShadows());
            if (thumbMoved)
            {
                renderer.SetThumbs(BuildThumbQuads());
            }
        }
        return moving;
    }

    int Scene::PickEntry(const Ray& ray) const
    {
        int best = -1;
        float bestT = 1e30f;
        for (const Item& item : m_layout.items)
        {
            const Anim& anim = m_anims[item.index];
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

    void Scene::MoveEntry(int index, float x, float z, GlRenderer& renderer)
    {
        if (index < 0 || index >= static_cast<int>(m_layout.items.size()))
        {
            return;
        }
        Item& item = m_layout.items[index];
        item.x = x;
        item.z = z;
        WriteBlocks(index, &renderer);
        // Only placed entries move, and each has its own range.
        if (const int range = m_rangeOf[index]; range >= 0 && m_ranges[range].count == static_cast<uint32_t>(item.partCount))
        {
            m_ranges[range] = ItemRange(item);
            renderer.SetBlockRange(static_cast<size_t>(range), m_ranges[range]);
        }
        renderer.SetShadows(BuildShadows());
        if (!m_entries[index].thumb.empty())
        {
            renderer.SetThumbs(BuildThumbQuads());
        }
        // The layout's bounds stay as they were, so the breadcrumb holds
        // still while the label follows the block.
        m_text = BuildText();
        renderer.SetText(m_text);
    }

    std::optional<Vec3> Scene::PickFloor(const Ray& ray) const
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

    int Scene::PickCrumb(const Ray& ray) const
    {
        if (m_crumbRanges.empty() || std::fabs(ray.direction.y) < 1e-6f)
        {
            return -1;
        }
        const float t = (TextLift - ray.origin.y) / ray.direction.y;
        if (t < 0)
        {
            return -1;
        }
        const Vec3 hit = ray.origin + ray.direction * t;
        if (std::fabs(hit.z - m_crumbZ) > m_crumbHalfHeight)
        {
            return -1;
        }
        for (size_t i = 0; i < m_crumbRanges.size(); ++i)
        {
            if (hit.x >= m_crumbRanges[i].x0 && hit.x <= m_crumbRanges[i].x1)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    Vec3 Scene::Anchor(int index) const
    {
        const Item& item = m_layout.items[index];
        return {item.x, item.top + m_anims[index].lift, item.z};
    }
}
