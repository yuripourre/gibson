#include "SceneLabels.h"

#include "Theme.h"

namespace Gibson
{
    namespace
    {
        constexpr float LabelFontPx = 32;
        constexpr int LabelMaxPx = 300;
        constexpr float LabelHeight = 0.3f;
        constexpr float LabelGap = 0.36f;
        constexpr float CrumbFontPx = 44;
        constexpr float CrumbHeight = 0.5f;
        constexpr float CrumbFrontOffset = 0.9f;
        constexpr float CrumbIndent = 0.2f;

        QuadInstance TextQuad(float cx, float cz, float w, float h, const AtlasRect& r, int atlasW, int atlasH, Vec3 color)
        {
            return {{cx, h / 2 + BillboardLift, cz}, {w / 2, 0, 0}, {0, h / 2, 0},
                {static_cast<float>(r.x) / atlasW, static_cast<float>(r.y) / atlasH, static_cast<float>(r.x + r.w) / atlasW,
                    static_cast<float>(r.y + r.h) / atlasH},
                {color.x, color.y, color.z, 1}, BillboardQuad};
        }
    }

    std::vector<TextRequest> SceneLabels::Requests(const std::vector<Entry>& entries, const std::vector<std::string>& crumbs,
        const std::string& emptyNote)
    {
        std::vector<TextRequest> requests;
        requests.reserve(entries.size() + crumbs.size() + 2);
        if (entries.empty())
        {
            requests.push_back({emptyNote, LabelFontPx, false, 0});
        }
        for (const Entry& entry : entries)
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

    void SceneLabels::SetAtlas(const TextImage& image, size_t crumbCount)
    {
        m_rects = image.rects;
        m_width = image.width;
        m_height = image.height;
        m_crumbCount = crumbCount;
    }

    void SceneLabels::Clear()
    {
        m_rects.clear();
        m_crumbs = {};
    }

    std::vector<QuadInstance> SceneLabels::Build(const Layout& layout, size_t entryCount, bool dark, const std::optional<CrumbPlacement>& placement)
    {
        std::vector<QuadInstance> quads;
        m_crumbs.segments.clear();
        const size_t labelCount = entryCount == 0 ? 1 : entryCount;
        if (m_rects.size() != labelCount + m_crumbCount + 1)
        {
            return quads;
        }
        const Palette& palette = PaletteFor(dark);
        const int W = m_width, H = m_height;

        if (entryCount == 0)
        {
            const AtlasRect& r = m_rects[0];
            quads.push_back(TextQuad(layout.centerX, layout.centerZ, LabelHeight * r.w / r.h, LabelHeight, r, W, H, palette.subtext));
        }
        for (const Item& item : layout.items)
        {
            const AtlasRect& r = m_rects[static_cast<size_t>(item.index)];
            const float w = LabelHeight * r.w / r.h;
            quads.push_back(TextQuad(item.x, item.z + item.footprint / 2 + LabelGap, w, LabelHeight, r, W, H, palette.text));
        }

        const AtlasRect& separator = m_rects.back();
        const float separatorWidth = CrumbHeight * separator.w / separator.h;
        float total = 0;
        for (size_t i = 0; i < m_crumbCount; ++i)
        {
            const AtlasRect& r = m_rects[labelCount + i];
            total += CrumbHeight * r.w / r.h + (i + 1 < m_crumbCount ? separatorWidth : 0);
        }
        float x;
        if (placement)
        {
            // Ends at the pad's header, right-aligned.
            m_crumbs.z = placement->z;
            x = placement->rightX - total;
        }
        else
        {
            // Along the front edge, left-aligned with the grid.
            m_crumbs.z = layout.centerZ + layout.depth / 2 + CrumbFrontOffset;
            x = layout.centerX - layout.width / 2 + CrumbIndent;
        }
        m_crumbs.halfHeight = CrumbHeight / 2;
        for (size_t i = 0; i < m_crumbCount; ++i)
        {
            const AtlasRect& r = m_rects[labelCount + i];
            const float w = CrumbHeight * r.w / r.h;
            quads.push_back(TextQuad(x + w / 2, m_crumbs.z, w, CrumbHeight, r, W, H, palette.text));
            m_crumbs.segments.emplace_back(x, x + w);
            x += w;
            if (i + 1 < m_crumbCount)
            {
                quads.push_back(TextQuad(x + separatorWidth / 2, m_crumbs.z, separatorWidth, CrumbHeight, separator, W, H, palette.separator));
                x += separatorWidth;
            }
        }
        return quads;
    }
}
