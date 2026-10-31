#pragma once

#include "LandParts.h"

#include "GlRenderer.h"
#include "TextAtlas.h"
#include "Thumbs.h"

#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // The pictures the landscape shows: its labels, rasterized into an atlas
    // by the caller, and the apps' icons, loaded by the thumbnail loader.
    // Holds the atlas answers between rebuilds; asks nothing of the parts.
    class LandAtlas
    {
    public:
        // The text to rasterize for `geometry`'s labels, and a key that changes with it.
        static std::vector<TextRequest> LabelRequests(const LandGeometry& geometry);
        static std::string LabelsKey(const LandGeometry& geometry);
        // The apps whose icons the buildings show, once each, and a key that
        // changes with them. Tiles for them (entry = position in AppIcons())
        // come back through SetIconTiles.
        static std::vector<std::string> AppIcons(const LandGeometry& geometry);
        static std::string IconsKey(const LandGeometry& geometry);

        // The rasterized labels for the text under `key`.
        void SetLabelRects(const TextImage& image, const std::string& key);
        void SetIconTiles(const ThumbImage& image, const LandGeometry& geometry);

        // Sends the labels (when the atlas matches `geometry`) and icons to the renderer.
        void Upload(const LandGeometry& geometry, GlRenderer& renderer) const;
        void UploadIcons(const LandGeometry& geometry, GlRenderer& renderer) const;

    private:
        std::map<std::string, ThumbImage::Tile> m_iconTiles;
        std::string m_rectsKey;
        std::vector<AtlasRect> m_rects;
        int m_atlasWidth{1}, m_atlasHeight{1};
    };
}
