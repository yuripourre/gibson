#pragma once

#include "Entry.h"
#include "Instances.h"
#include "Layout.h"
#include "TextAtlas.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    // Where the breadcrumb stands, segment by segment. Each segment's x
    // extent is its width; the quads face the camera.
    struct CrumbBar
    {
        // Each segment's x extent, left to right.
        std::vector<std::pair<float, float>> segments;
        float z{};
        float halfHeight{};
    };

    // Where a breadcrumb ends instead of running along the front edge: its
    // right end and its z, with the text laid out leftward from there.
    struct CrumbPlacement
    {
        float rightX{};
        float z{};
    };

    // The names under the entries (or a note when there are none) and the
    // breadcrumb along the front, as camera-facing text quads.
    class SceneLabels
    {
    public:
        // What to rasterize: one label per entry (or the `emptyNote`), then the
        // breadcrumb segments, then the separator.
        static std::vector<TextRequest> Requests(const std::vector<Entry>& entries, const std::vector<std::string>& crumbs,
            const std::string& emptyNote);

        // The rasterized atlas for those requests, with `crumbCount` crumbs.
        void SetAtlas(const TextImage& image, size_t crumbCount);
        void Clear();

        // Quads for the labels and the breadcrumb (none until the atlas
        // matches `entryCount`); also lays out the breadcrumb bar.
        // When `placement` is set, the breadcrumb ends there (the pad's header).
        std::vector<QuadInstance> Build(const Layout& layout, size_t entryCount, bool dark, const std::optional<CrumbPlacement>& placement = std::nullopt);
        const CrumbBar& Crumbs() const { return m_crumbs; }

    private:
        std::vector<AtlasRect> m_rects;
        int m_width{1}, m_height{1};
        size_t m_crumbCount{};
        CrumbBar m_crumbs;
    };
}
