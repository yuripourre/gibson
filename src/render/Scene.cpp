#include "Scene.h"

#include "scene/ScenePicker.h"
#include "scene/Shadows.h"

#include <unordered_map>

namespace Gibson
{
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

    void Scene::SetBrowsePad(size_t padStart, PadRect pad, Layout padLayout, Layout worldLayout)
    {
        m_hasBrowsePad = true;
        m_padStart = padStart;
        m_padRect = pad;
        m_padLayout = std::move(padLayout);
        m_worldLayout = std::move(worldLayout);
    }

    void Scene::ClearBrowsePad()
    {
        m_hasBrowsePad = false;
        m_padStart = 0;
        m_padRect = {};
        m_padLayout = {};
        m_worldLayout = {};
    }

    void Scene::SetEntries(std::vector<Entry> entries, const std::set<std::string>& appearingUris, bool allAppear, const Layout* placed)
    {
        m_entries = std::move(entries);
        m_layout = placed ? *placed : ComputeLayout(m_entries, m_formats);
        m_thumbs.clear();
        m_labels.Clear();
        m_text.clear();

        m_anims.Reset(m_entries.size());
        m_firstInstance.resize(m_entries.size());
        int instances = 0;
        for (const Item& item : m_layout.items)
        {
            m_firstInstance[static_cast<size_t>(item.index)] = instances;
            instances += item.partCount;
            if (allAppear || appearingUris.count(m_entries[static_cast<size_t>(item.index)].uri))
            {
                m_anims.Appear(static_cast<size_t>(item.index));
            }
        }
        m_blocks.assign(static_cast<size_t>(instances), BlockInstance{});
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            WriteBlocks(i, nullptr);
        }
        m_cull = BuildCullRanges(m_layout, m_firstInstance);
        RebuildModelBatches();
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            WriteModel(i, nullptr);
        }
    }

    std::optional<CrumbPlacement> Scene::CrumbSpot() const
    {
        constexpr float GatewayGap = 0.3f;
        if (!m_hasBrowsePad)
        {
            return std::nullopt;
        }
        const Item* gateway = LayoutItemFor(m_padLayout, static_cast<int>(m_padStart));
        if (gateway == nullptr)
        {
            return std::nullopt;
        }
        return CrumbPlacement{gateway->x - gateway->footprint / 2 - GatewayGap, gateway->z};
    }

    void Scene::SetTheme(bool dark)
    {
        m_dark = dark;
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            WriteBlocks(i, nullptr);
            WriteModel(i, nullptr);
        }
        RebuildText();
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

    void Scene::WriteBlocks(size_t index, GlRenderer* renderer)
    {
        const Item* item = LayoutItemFor(m_layout, static_cast<int>(index));
        if (item == nullptr)
        {
            return;
        }
        const size_t first = static_cast<size_t>(m_firstInstance[index]);
        m_writer.Write(*item, m_entries[index], m_anims[index], m_dark, &m_blocks[first]);
        if (renderer)
        {
            for (int p = 0; p < item->partCount; ++p)
            {
                renderer->UpdateBlock(static_cast<int>(first) + p, m_blocks[first + static_cast<size_t>(p)]);
            }
        }
    }

    std::vector<TextRequest> Scene::TextRequests(const std::vector<std::string>& crumbs, const std::string& emptyNote) const
    {
        return SceneLabels::Requests(m_entries, crumbs, emptyNote);
    }

    void Scene::SetTextRects(const TextImage& image, size_t crumbCount, GlRenderer& renderer)
    {
        m_labels.SetAtlas(image, crumbCount);
        RebuildText();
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
        renderer.SetThumbs(BuildThumbQuads(m_layout, m_anims, m_thumbs, m_entries, m_formats));
    }

    void Scene::WriteModel(size_t index, GlRenderer* renderer)
    {
        if (index >= m_entryModel.size())
        {
            return;
        }
        const auto [batch, slot] = m_entryModel[index];
        if (batch < 0 || slot < 0)
        {
            return;
        }
        const Item* item = LayoutItemFor(m_layout, static_cast<int>(index));
        if (item == nullptr)
        {
            return;
        }
        ModelInstance instance{};
        m_modelWriter.Write(*item, m_entries[index], m_anims[index], m_dark, &instance);
        m_modelBatches[static_cast<size_t>(batch)].instances[static_cast<size_t>(slot)] = instance;
        if (renderer)
        {
            renderer->UpdateModel(static_cast<size_t>(batch), static_cast<size_t>(slot), instance);
        }
    }

    void Scene::RebuildModelBatches()
    {
        m_modelBatches.clear();
        m_entryModel.assign(m_entries.size(), {-1, -1});
        std::unordered_map<const ModelMesh*, int> batchOf;
        for (size_t index = 0; index < m_entries.size(); ++index)
        {
            if (!m_entries[index].mesh)
            {
                continue;
            }
            const ModelMesh* key = m_entries[index].mesh.get();
            int batch = -1;
            if (const auto it = batchOf.find(key); it != batchOf.end())
            {
                batch = it->second;
            }
            else
            {
                batch = static_cast<int>(m_modelBatches.size());
                batchOf.emplace(key, batch);
                m_modelBatches.push_back({m_entries[index].mesh, {}});
            }
            const int slot = static_cast<int>(m_modelBatches[static_cast<size_t>(batch)].instances.size());
            m_modelBatches[static_cast<size_t>(batch)].instances.emplace_back();
            m_entryModel[index] = {batch, slot};
        }
    }

    void Scene::Upload(GlRenderer& renderer)
    {
        renderer.SetBlocks(m_blocks, m_cull.ranges);
        renderer.SetModels(m_modelBatches);
        renderer.SetShadows(BuildShadows(m_layout, m_anims));
        renderer.SetThumbs(BuildThumbQuads(m_layout, m_anims, m_thumbs, m_entries, m_formats));
        renderer.SetText(m_text);
    }

    bool Scene::Step(float seconds, GlRenderer& renderer)
    {
        const std::vector<size_t> moved = m_anims.Step(seconds);
        bool thumbMoved = false;
        for (size_t index : moved)
        {
            WriteBlocks(index, &renderer);
            WriteModel(index, &renderer);
            thumbMoved = thumbMoved || !m_entries[index].thumb.empty();
        }
        if (!moved.empty())
        {
            renderer.SetShadows(BuildShadows(m_layout, m_anims));
            if (thumbMoved)
            {
                renderer.SetThumbs(BuildThumbQuads(m_layout, m_anims, m_thumbs, m_entries, m_formats));
            }
        }
        return !moved.empty();
    }

    void Scene::MoveEntry(int index, float x, float z, GlRenderer& renderer)
    {
        Item* item = LayoutItemFor(m_layout, index);
        if (item == nullptr)
        {
            return;
        }
        item->x = x;
        item->z = z;
        WriteBlocks(static_cast<size_t>(index), &renderer);
        WriteModel(static_cast<size_t>(index), &renderer);
        // Only placed entries move, and each has its own range.
        if (const int range = m_cull.rangeOf[static_cast<size_t>(index)]; range >= 0 &&
            m_cull.ranges[static_cast<size_t>(range)].count == static_cast<uint32_t>(item->partCount))
        {
            m_cull.ranges[static_cast<size_t>(range)] = ItemRange(*item, static_cast<uint32_t>(m_firstInstance[static_cast<size_t>(index)]));
            renderer.SetBlockRange(static_cast<size_t>(range), m_cull.ranges[static_cast<size_t>(range)]);
        }
        renderer.SetShadows(BuildShadows(m_layout, m_anims));
        if (!m_entries[static_cast<size_t>(index)].thumb.empty())
        {
            renderer.SetThumbs(BuildThumbQuads(m_layout, m_anims, m_thumbs, m_entries, m_formats));
        }
        // The layout's bounds stay as they were, so the breadcrumb holds
        // still while the label follows the block.
        RebuildText();
        renderer.SetText(m_text);
    }

    int Scene::PickEntry(const Ray& ray) const
    {
        return Gibson::PickEntry(m_layout, m_anims, ray);
    }

    std::optional<Vec3> Scene::PickFloor(const Ray& ray) const
    {
        return Gibson::PickFloor(ray);
    }

    int Scene::PickCrumb(const Ray& ray) const
    {
        return Gibson::PickCrumb(m_labels.Crumbs(), ray);
    }

    Vec3 Scene::Anchor(int index) const
    {
        return AnchorOf(m_layout, m_anims, index);
    }
}
