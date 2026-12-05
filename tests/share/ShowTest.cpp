#include "Show.h"

#include "TempDir.h"

#include <algorithm>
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
        EXPECT_TRUE(IsShowSubtitle("movie.srt"));
        EXPECT_TRUE(IsShowSubtitle("/tmp/Movie.VTT"));
        EXPECT_TRUE(IsShowSubtitle("clip.ass"));
        EXPECT_TRUE(IsShowSubtitle("clip.ssa"));
        EXPECT_FALSE(IsShowSubtitle("clip.mp4"));
        EXPECT_FALSE(IsShowSubtitle("notes.txt"));
    }

    TEST(ShowArgv, NamesThePlayerAndKeepsPhotosUp)
    {
        const std::vector<std::string> files{"/tmp/a.png", "/tmp/b.png"};
        EXPECT_TRUE(ShowArgv(ShowPlayerKind::None, files, true).empty());
        EXPECT_TRUE(ShowArgv(ShowPlayerKind::Mpv, {}, true).empty());

        const std::vector<std::string> photos = ShowArgv(ShowPlayerKind::Mpv, files, true);
        EXPECT_EQ(photos, (std::vector<std::string>{"mpv", "--fullscreen", "--force-window=immediate", "--really-quiet", "--osc=yes", "--osd-level=1",
                                "--sid=auto", "--subs-fallback=yes", "--sub-auto=fuzzy", "--sub-visibility=yes", "--subs-with-matching-audio=yes",
                                "--image-display-duration=inf",
                                "/tmp/a.png", "/tmp/b.png"}));
        const std::vector<std::string> movie = ShowArgv(ShowPlayerKind::Mpv, {"/tmp/a.mp4"}, false, "/tmp/show.sock");
        EXPECT_EQ(movie, (std::vector<std::string>{"mpv", "--fullscreen", "--force-window=immediate", "--really-quiet", "--osc=yes", "--osd-level=3",
                              "--sid=auto", "--subs-fallback=yes", "--sub-auto=fuzzy", "--sub-visibility=yes", "--subs-with-matching-audio=yes",
                              "--input-ipc-server=/tmp/show.sock",
                              "/tmp/a.mp4"}));

        // ffplay takes one file.
        EXPECT_EQ(ShowArgv(ShowPlayerKind::Ffplay, files, false), (std::vector<std::string>{"ffplay", "-fs", "/tmp/a.png"}));
        const std::vector<std::string> vlc = ShowArgv(ShowPlayerKind::Vlc, {"/tmp/a.mp4"}, false, "/tmp/show.sock");
        EXPECT_EQ(vlc, (std::vector<std::string>{"vlc", "--fullscreen", "--play-and-exit", "--no-one-instance", "--no-one-instance-when-started-from-file",
                             "--no-video-title-show", "--no-qt-privacy-ask", "--no-qt-error-dialogs", "--qt-fs-controller", "--qt-notification=0",
                             "--sub-autodetect-file", "--sub-autodetect-fuzzy=4", "--sub-language=any", "--sub-track=0", "--extraintf=oldrc",
                             "--rc-unix=/tmp/show.sock", "/tmp/a.mp4"}));
        const std::vector<std::string> slides = ShowArgv(ShowPlayerKind::Vlc, files, true, "/tmp/show.sock");
        EXPECT_EQ(slides.back(), "/tmp/b.png");
        EXPECT_NE(std::find(slides.begin(), slides.end(), "--image-duration=-1"), slides.end());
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

    TEST(ShowControl, NamesThePlayerCommands)
    {
        EXPECT_EQ(ShowControlLine("pause"), "{\"command\":[\"cycle\",\"pause\"]}\n");
        EXPECT_EQ(ShowControlLine("next"), "{\"command\":[\"playlist-next\"]}\n");
        EXPECT_EQ(ShowControlLine("previous"), "{\"command\":[\"playlist-prev\"]}\n");
        EXPECT_EQ(ShowControlLine("forward"), "{\"command\":[\"seek\"," + std::to_string(ShowSeekSeconds) + ",\"relative\"]}\n");
        EXPECT_EQ(ShowControlLine("back"), "{\"command\":[\"seek\",-" + std::to_string(ShowSeekSeconds) + ",\"relative\"]}\n");
        EXPECT_EQ(ShowControlLine("subtitles"), "{\"command\":[\"cycle\",\"sub-visibility\"]}\n");
        EXPECT_EQ(ShowControlLine("seek:90"), "{\"command\":[\"seek\",90,\"absolute\"]}\n");
        EXPECT_FALSE(ShowControlLine("seek:"));
        EXPECT_FALSE(ShowControlLine("seek:1a"));
        EXPECT_FALSE(ShowControlLine("stop"));
        EXPECT_EQ(ShowVlcControlLine("pause"), "pause\n");
        EXPECT_EQ(ShowVlcControlLine("next"), "next\n");
        EXPECT_EQ(ShowVlcControlLine("previous"), "prev\n");
        EXPECT_EQ(ShowVlcControlLine("forward"), "seek +" + std::to_string(ShowSeekSeconds) + "\n");
        EXPECT_EQ(ShowVlcControlLine("back"), "seek -" + std::to_string(ShowSeekSeconds) + "\n");
        EXPECT_EQ(ShowVlcControlLine("subtitles"), "key subtitle-toggle\n");
        EXPECT_EQ(ShowVlcControlLine("seek:90"), "seek 90\n");
        EXPECT_FALSE(ShowVlcControlLine("seek:"));
        EXPECT_FALSE(ShowVlcControlLine("stop"));
    }

    TEST(ShowSidecars, ASubtitleBesideAVideoIsIncluded)
    {
        TestSupport::TempDir dir;
        dir.MakeFile("movie.mp4", "x");
        dir.MakeFile("movie.srt", "1");
        dir.MakeFile("other.srt", "1");
        dir.MakeFile("photo.png", "x");
        const std::vector<std::string> with = ShowWithSidecars({dir / "movie.mp4", dir / "photo.png"});
        EXPECT_EQ(with.size(), 3u);
        EXPECT_EQ(with[0], dir / "movie.mp4");
        EXPECT_EQ(with[1], dir / "photo.png");
        EXPECT_EQ(with[2], dir / "movie.srt");
        const std::vector<std::string> again = ShowWithSidecars({dir / "movie.mp4", dir / "movie.srt"});
        EXPECT_EQ(again.size(), 2u);
    }
}
