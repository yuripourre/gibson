#include "LandAtlas.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr int LabelPixelSize = 32;
    }

    std::vector<TextRequest> LandAtlas::LabelRequests(const LandGeometry& geometry)
    {
        std::vector<TextRequest> requests;
        requests.reserve(geometry.labels.size());
        for (const LandLabel& label : geometry.labels)
        {
            requests.push_back({label.text, LabelPixelSize, false, 0});
        }
        return requests;
    }

    std::string LandAtlas::LabelsKey(const LandGeometry& geometry)
    {
        std::string key;
        for (const LandLabel& label : geometry.labels)
        {
            key += label.text;
            key += '\n';
        }
        return key;
    }

    std::vector<std::string> LandAtlas::AppIcons(const LandGeometry& geometry)
    {
        std::vector<std::string> ids;
        for (const LandIcon& icon : geometry.icons)
        {
            if (std::find(ids.begin(), ids.end(), icon.appId) == ids.end())
            {
                ids.push_back(icon.appId);
            }
        }
        return ids;
    }

    std::string LandAtlas::IconsKey(const LandGeometry& geometry)
    {
        std::string key;
        for (const std::string& id : AppIcons(geometry))
        {
            key += id;
            key += '\n';
            for (const LandIcon& icon : geometry.icons)
            {
                if (icon.appId == id)
                {
                    // The file is part of the key, so a picture found after the
                    // first sample is loaded.
                    key += icon.file;
                    break;
                }
            }
            key += '\n';
        }
        return key;
    }

    void LandAtlas::SetLabelRects(const TextImage& image, const std::string& key)
    {
        m_rectsKey = key;
        m_rects = image.rects;
        m_atlasWidth = image.width;
        m_atlasHeight = image.height;
    }

    void LandAtlas::SetIconTiles(const ThumbImage& image, const LandGeometry& geometry)
    {
        const std::vector<std::string> ids = AppIcons(geometry);
        m_iconTiles.clear();
        for (const ThumbImage::Tile& tile : image.tiles)
        {
            if (tile.entry >= 0 && static_cast<size_t>(tile.entry) < ids.size())
            {
                m_iconTiles[ids[static_cast<size_t>(tile.entry)]] = tile;
            }
        }
    }

    void LandAtlas::Upload(const LandGeometry& geometry, GlRenderer& renderer) const
    {
        if (m_rectsKey == LabelsKey(geometry) && m_rects.size() == geometry.labels.size())
        {
            renderer.SetLandText(QuadsForLabels(geometry.labels, m_rects, m_atlasWidth, m_atlasHeight));
        }
        else if (geometry.labels.empty())
        {
            renderer.SetLandText({});
        }
        UploadIcons(geometry, renderer);
    }

    void LandAtlas::UploadIcons(const LandGeometry& geometry, GlRenderer& renderer) const
    {
        renderer.SetLandIcons(QuadsForIcons(geometry.icons, m_iconTiles));
    }
}
