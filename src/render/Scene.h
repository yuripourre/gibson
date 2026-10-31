#pragma once

#include "GlRenderer.h"
#include "Layout.h"
#include "passes/ModelPass.h"
#include "TextAtlas.h"
#include "Thumbs.h"
#include "scene/ModelWriter.h"
#include "scene/BlockWriter.h"
#include "scene/CullRanges.h"
#include "scene/EntryAnimations.h"
#include "scene/SceneLabels.h"
#include "scene/ThumbQuads.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // The uris in `next` that `previous` did not have: what grows in on a refresh.
    std::set<std::string> AppearingUris(const std::vector<Entry>& previous, const std::vector<Entry>& next);

    // The current folder (or the world) as blocks: entries, their layout and
    // animation, and the GPU instance data derived from them, kept in step and
    // pushed to the renderer. The work is done by the parts under scene/:
    // EntryAnimations, BlockWriter, BuildShadows, BuildThumbQuads,
    // SceneLabels, the pickers and BuildCullRanges. Pure CPU; GlRenderer uploads.
    class Scene
    {
    public:
        // Entries take their shapes and colors from `formats`, which must outlive the scene.
        explicit Scene(const FormatRegistry& formats)
            : m_formats{formats}
            , m_writer{formats}
        , m_modelWriter{formats}
        {
        }

        // `appearing` lists entries that grow in instead of popping. Entries are
        // laid out on the grid unless `placed` gives their positions.
        void SetEntries(std::vector<Entry> entries, const std::set<std::string>& appearingUris, bool allAppear,
            const Layout* placed = nullptr);
        // While a folder pad is open: crumbs sit on the pad; the district uses `worldLayout`.
        void SetBrowsePad(size_t padStart, PadRect pad, Layout padLayout, Layout worldLayout);
        void ClearBrowsePad();
        void SetTheme(bool dark);

        const std::vector<Entry>& Entries() const { return m_entries; }
        const Layout& GetLayout() const { return m_layout; }
        const Layout& DistrictLayout() const { return m_hasBrowsePad ? m_worldLayout : m_layout; }
        bool HasBrowsePad() const { return m_hasBrowsePad; }
        size_t PadStart() const { return m_padStart; }
        const PadRect& BrowsePad() const { return m_padRect; }
        bool IsPadEntry(int index) const { return m_hasBrowsePad && index >= static_cast<int>(m_padStart); }
        // Boxes around runs of blocks, for culling: a row of the grid, or
        // each placed entry on its own.
        const std::vector<InstanceRange>& Ranges() const { return m_cull.ranges; }
        int IndexOf(const std::string& uri) const;

        void SetHighlight(int hovered, int selected) { m_anims.SetHighlight(hovered, selected); }
        int Hovered() const { return m_anims.Hovered(); }
        int Selected() const { return m_anims.Selected(); }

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
        void WriteBlocks(size_t index, GlRenderer* renderer);
        void WriteModel(size_t index, GlRenderer* renderer);
        void RebuildModelBatches();
        void RebuildText()
        {
            m_text = m_labels.Build(m_layout, m_entries.size(), m_dark, CrumbSpot());
        }
        // While browsing: the crumb ends just left of the way up, in the pad's header.
        std::optional<CrumbPlacement> CrumbSpot() const;

        const FormatRegistry& m_formats;
        BlockWriter m_writer;
        ModelWriter m_modelWriter;
        std::vector<Entry> m_entries;
        Layout m_layout;
        bool m_hasBrowsePad{};
        size_t m_padStart{};
        PadRect m_padRect{};
        Layout m_padLayout;
        Layout m_worldLayout;
        EntryAnimations m_anims;
        // Where each entry's instances start in m_blocks.
        std::vector<int> m_firstInstance;
        std::vector<BlockInstance> m_blocks;
        std::vector<ModelDrawBatch> m_modelBatches;
        // Per entry: batch index and instance index, or (-1, -1).
        std::vector<std::pair<int, int>> m_entryModel;
        CullRanges m_cull;
        std::vector<Thumb> m_thumbs;
        SceneLabels m_labels;
        std::vector<QuadInstance> m_text;
        bool m_dark{true};
    };
}
