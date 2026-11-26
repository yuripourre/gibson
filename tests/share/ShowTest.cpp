#include "Show.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ShowMime, ImagesAndVideosCount)
    {
        EXPECT_TRUE(IsShowMime("image/png"));
        EXPECT_TRUE(IsShowMime("image/jpeg"));
        EXPECT_TRUE(IsShowMime("video/mp4"));
        EXPECT_TRUE(IsShowMime("video/webm"));
        EXPECT_FALSE(IsShowMime("text/plain"));
        EXPECT_FALSE(IsShowMime("application/pdf"));
        EXPECT_FALSE(IsShowMime(""));
        EXPECT_FALSE(IsShowMime("image"));
    }

    TEST(ShowArgv, NamesThePlayerAndKeepsPhotosUp)
    {
        const std::vector<std::string> files{"/tmp/a.png", "/tmp/b.png"};
        EXPECT_TRUE(ShowArgv(ShowPlayerKind::None, files, true).empty());
        EXPECT_TRUE(ShowArgv(ShowPlayerKind::Mpv, {}, true).empty());

        const std::vector<std::string> photos = ShowArgv(ShowPlayerKind::Mpv, files, true);
        EXPECT_EQ(photos, (std::vector<std::string>{"mpv", "--fullscreen", "--force-window=immediate", "--really-quiet", "--image-display-duration=inf",
                                "/tmp/a.png", "/tmp/b.png"}));
        const std::vector<std::string> movie = ShowArgv(ShowPlayerKind::Mpv, {"/tmp/a.mp4"}, false);
        EXPECT_EQ(movie, (std::vector<std::string>{"mpv", "--fullscreen", "--force-window=immediate", "--really-quiet", "/tmp/a.mp4"}));

        // ffplay takes one file.
        EXPECT_EQ(ShowArgv(ShowPlayerKind::Ffplay, files, false), (std::vector<std::string>{"ffplay", "-fs", "/tmp/a.png"}));
        EXPECT_EQ(ShowArgv(ShowPlayerKind::Vlc, files, false),
            (std::vector<std::string>{"cvlc", "--fullscreen", "--play-and-exit", "/tmp/a.png", "/tmp/b.png"}));
    }

    TEST(ShowRequest, RefusesBeforeAnyBytesMove)
    {
        EXPECT_EQ(ShowRequestError(1, false, ShowPlayerKind::Mpv), ShowNoDisplay);
        EXPECT_EQ(ShowRequestError(1, true, ShowPlayerKind::None), ShowNoPlayer);
        EXPECT_EQ(ShowRequestError(0, true, ShowPlayerKind::Mpv), ShowNothing);
        EXPECT_EQ(ShowRequestError(MaxShowFiles + 1, true, ShowPlayerKind::Ffplay), ShowTooMany);
        EXPECT_FALSE(ShowRequestError(1, true, ShowPlayerKind::Vlc));
        EXPECT_FALSE(ShowRequestError(MaxShowFiles, true, ShowPlayerKind::Mpv));
    }

    TEST(ShowStop, OnlyTheComputerThatStartedItMayStopIt)
    {
        EXPECT_EQ(ShowStopRefusal("", "alice"), ShowStopNone);
        EXPECT_EQ(ShowStopRefusal("alice", "bob"), ShowStopNone);
        EXPECT_FALSE(ShowStopRefusal("alice", "alice"));

        ShowStage stage;
        EXPECT_EQ(stage.Stop("alice"), ShowStopNone);
        EXPECT_EQ(stage.Stop("bob"), ShowStopNone);
        stage.StopPlayer();
    }
}
