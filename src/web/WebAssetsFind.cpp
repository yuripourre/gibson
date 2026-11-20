#include "WebAssets.h"

namespace Gibson
{
    const WebAsset* FindWebAsset(std::string_view path)
    {
        for (const WebAsset& asset : WebAssets())
        {
            if (path == asset.name)
            {
                return &asset;
            }
        }
        return nullptr;
    }
}
