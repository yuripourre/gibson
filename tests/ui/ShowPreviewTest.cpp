#include "sharing/ShowPreview.h"

#include <algorithm>
#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ShowPreview, UsesThePictureOrTheFirstFrameOfTheVideo)
    {
        EXPECT_EQ(ShowPreviewSource({"/tmp/movie.srt", "/tmp/clip.mp4", "/tmp/photo.png"}), "/tmp/clip.mp4");
        EXPECT_EQ(ShowPreviewSource({"/tmp/photo.png", "/tmp/clip.mp4"}), "/tmp/photo.png");
        EXPECT_TRUE(ShowPreviewSource({"/tmp/notes.txt", "/tmp/movie.srt"}).empty());
        EXPECT_EQ(ShowPreviewMedia({"/tmp/movie.srt", "/tmp/clip.mp4", "/tmp/notes.txt", "/tmp/photo.png"}), (std::vector<std::string>{"/tmp/clip.mp4", "/tmp/photo.png"}));
        EXPECT_TRUE(ShowPreviewIsImage("/tmp/photo.png"));
        EXPECT_FALSE(ShowPreviewIsImage("/tmp/clip.mp4"));

        const std::vector<std::string> frame = ShowFrameArgv("/tmp/clip.mp4", "/tmp/still.jpg");
        EXPECT_EQ(frame.front(), "ffmpeg");
        EXPECT_EQ(frame.back(), "/tmp/still.jpg");
        EXPECT_NE(std::find(frame.begin(), frame.end(), "/tmp/clip.mp4"), frame.end());
        EXPECT_NE(std::find(frame.begin(), frame.end(), "-frames:v"), frame.end());

        const std::string kept = ShowPreviewPath("abc");
        EXPECT_NE(kept.find("show-preview"), std::string::npos);
        EXPECT_NE(kept.find("abc.jpg"), std::string::npos);
    }
}
