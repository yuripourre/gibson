#include "ShowPreview.h"

#include "ShareFiles.h"
#include "Show.h"

#include <gio/gio.h>

namespace Gibson
{
    namespace
    {
        // How much of the start ffmpeg may read while it picks a frame.
        constexpr int ShowFrameScanSeconds = 8;
        // The island paints it small. This is enough for that.
        constexpr int ShowFrameEdge = 256;
        constexpr const char* ShowPreviewFolder = "show-preview";
    }

    std::string ShowPreviewSource(const std::vector<std::string>& paths)
    {
        for (const std::string& path : paths)
        {
            if (IsShowSubtitle(path))
            {
                continue;
            }
            if (IsShowMime(GuessMime(path)))
            {
                return path;
            }
        }
        return {};
    }

    std::vector<std::string> ShowPreviewMedia(const std::vector<std::string>& paths)
    {
        std::vector<std::string> media;
        for (const std::string& path : paths)
        {
            if (IsShowSubtitle(path) || !IsShowMime(GuessMime(path)))
            {
                continue;
            }
            media.push_back(path);
        }
        return media;
    }

    bool ShowPreviewIsImage(const std::string& path)
    {
        return GuessMime(path).starts_with("image/");
    }

    std::vector<std::string> ShowFrameArgv(const std::string& media, const std::string& jpeg)
    {
        return {"ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-t", std::to_string(ShowFrameScanSeconds), "-i", media, "-vf",
            std::string("thumbnail,scale=") + std::to_string(ShowFrameEdge) + ":-2", "-frames:v", "1", jpeg};
    }

    std::string ShowPreviewPath(const std::string& fingerprint)
    {
        g_autofree char* path = g_build_filename(g_get_user_cache_dir(), "gibson", ShowPreviewFolder, (fingerprint + ".jpg").c_str(), nullptr);
        return path;
    }
}
