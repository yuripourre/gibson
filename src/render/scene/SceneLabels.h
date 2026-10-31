#pragma once

#include "Entry.h"
#include "Instances.h"
#include "Layout.h"
#include "TextAtlas.h"

#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    // Where the breadcrumb lies on the floor, segment by segment.
    struct CrumbBar
    {
        // Each segment's x extent, left to right.
        std::vector<std::pair<float, float>> segments;
        float z{};
        float halfHeight{};
    };

    // The names under the entries (or a note when there are none) and the
    // breadcrumb along the front, as text quads from a rasterized atlas.
    class SceneLabels
    {
    public:
        // Text lies this far above the floor.
        static constexpr float TextLift = 0.012f;

        // What to rasterize: one label per entry (or the `emptyNote`), then the
        // breadcrumb segments, then the separator.
        static std::vector<TextRequest> Requests(const std::vector<Entry>& entries, const std::vector<std::string>& crumbs,
            const std::string& emptyNote);

        // The rasterized atlas for those requests, with `crumbCount` crumbs.
        void SetAtlas(const TextImage& image, size_t crumbCount);
        void Clear();

        // Quads for the labels and the breadcrumb (none until the atlas
        // matches `entryCount`); also lays out the breadcrumb bar.
        // When `crumbLayout` is set, the breadcrumb follows the pad, not the whole scene.
        std::vector<QuadInstance> Build(const Layout& layout, size_t entryCount, bool dark, const Layout* crumbLayout = nullptr);
        const CrumbBar& Crumbs() const { return m_crumbs; }

    private:
        std::vector<AtlasRect> m_rects;
        int m_width{1}, m_height{1};
        size_t m_crumbCount{};
        CrumbBar m_crumbs;
    };
}
