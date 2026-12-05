#pragma once

// A still of a picture or a video, painted on the screen that is showing it.

#include <string>
#include <vector>

namespace Gibson
{
    // The first image or video in `paths`. A subtitle on its own is not one.
    std::string ShowPreviewSource(const std::vector<std::string>& paths);
    // Every image and video in `paths`, in order. Subtitles stay with the video, not in this list.
    std::vector<std::string> ShowPreviewMedia(const std::vector<std::string>& paths);
    // A picture can be painted as it is. A video needs a frame taken from it.
    bool ShowPreviewIsImage(const std::string& path);
    // ffmpeg writes one frame of `media` to `jpeg`.
    std::vector<std::string> ShowFrameArgv(const std::string& media, const std::string& jpeg);
    // Where that frame is kept: ~/.cache/gibson/show-preview/<fingerprint>.jpg.
    std::string ShowPreviewPath(const std::string& fingerprint);
}
