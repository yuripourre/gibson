#pragma once

#include "GlRenderer.h"
#include "Layout.h"
#include "TextAtlas.h"
#include "Thumbs.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // The uris in `next` that `previous` did not have: what grows in on a refresh.
    std::set<std::string> AppearingUris(const std::vector<Entry>& previous, const std::vector<Entry>& next);

    // The current folder as blocks: entries, layout, per-entry animation and
    // the GPU instance data derived from them. Pure CPU; GlRenderer uploads.
    class Scene
    {
    public:
        // Entries take their shapes and colors from `formats`, which must outlive the scene.
        explicit Scene(const FormatRegistry& formats)
            : m_formats{formats}
        {
        }

        // `appearing` lists entries that grow in instead of popping. Entries are
        // laid out on the grid unless `placed` gives their positions.
        void SetEntries(std::vector<Entry> entries, const std::set<std::string>& appearingUris, bool allAppear,
            const Layout* placed = nullptr);
        void SetTheme(bool dark);

        const std::vector<Entry>& Entries() const { return m_entries; }
        const Layout& GetLayout() const { return m_layout; }
        // Boxes around runs of blocks, for culling: a row of the grid, or
        // each placed entry on its own.
        const std::vector<InstanceRange>& Ranges() const { return m_ranges; }
        int IndexOf(const std::string& uri) const;

        void SetHighlight(int hovered, int selected);
        int Hovered() const { return m_hovered; }
        int Selected() const { return m_selected; }

        // Text for the atlas: one label per entry (or the `emptyNote`), then
        // the breadcrumb segments, then the separator.
        std::vector<TextRequest> TextRequests(const std::vector<std::string>& crumbs, const std::string& emptyNote) const;
        void SetTextRects(const TextImage& image, size_t crumbCount, GlRenderer& renderer);
        void SetThumbTiles(const ThumbImage& image, GlRenderer& renderer);
        std::vector<ThumbRequest> ThumbRequests() const;

        // Pushes everything to the renderer (after a listing or theme change).
        void Upload(GlRenderer& renderer);
        // Advances animations, updating only what moved. Returns true while busy.
        bool Step(float seconds, GlRenderer& renderer);

        // Moves a placed entry (and its label, shadow and thumbnail).
        void MoveEntry(int index, float x, float z, GlRenderer& renderer);

        int PickEntry(const Ray& ray) const;
        // Where the ray meets the floor, if it does.
        std::optional<Vec3> PickFloor(const Ray& ray) const;
        // Breadcrumb segment under the ray, or -1.
        int PickCrumb(const Ray& ray) const;
        // Where a hover card should point: the top center of the block.
        Vec3 Anchor(int index) const;

    private:
        struct Anim
        {
            float lift{}, liftTarget{};
            float glow{}, glowTarget{};
            float appear{1};
        };

        struct Thumb
        {
            int entry;
            float u0, v0, u1, v1;
            float aspect;
        };

        void WriteBlocks(int index, GlRenderer* renderer);
        // The box an entry's blocks stay inside, lifted, hovered or growing in.
        InstanceRange ItemRange(const Item& item) const;
        std::vector<ShadowInstance> BuildShadows() const;
        std::vector<QuadInstance> BuildThumbQuads() const;
        std::vector<QuadInstance> BuildText();

        const FormatRegistry& m_formats;
        std::vector<Entry> m_entries;
        Layout m_layout;
        std::vector<Anim> m_anims;
        std::vector<int> m_firstInstance;
        std::vector<InstanceRange> m_ranges;
        // Which range holds each entry.
        std::vector<int> m_rangeOf;
        std::vector<BlockInstance> m_blocks;
        std::vector<Thumb> m_thumbs;
        bool m_dark{true};
        int m_hovered{-1};
        int m_selected{-1};

        // Atlas rects from the last rasterized text, in TextRequests() order.
        std::vector<AtlasRect> m_textRects;
        int m_textWidth{1}, m_textHeight{1};
        size_t m_crumbCount{};
        std::vector<QuadInstance> m_text;
        struct CrumbRange
        {
            float x0, x1;
        };
        std::vector<CrumbRange> m_crumbRanges;
        float m_crumbZ{}, m_crumbHalfHeight{};
    };
}
