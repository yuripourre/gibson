#include "DropTarget.h"

#include "TempDir.h"
#include "sharing/ShareFiles.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        PeerView Peer(PeerState state, bool paired, bool self = false)
        {
            PeerView peer;
            peer.fingerprint = "f";
            peer.state = state;
            peer.paired = paired;
            peer.self = self;
            return peer;
        }
    }

    TEST(DecideDrop, AnOnlinePairedDoorTakesIt)
    {
        const PeerView peer = Peer(PeerState::Online, true);
        const DropDecision decision = DecideDrop(&peer, {});
        EXPECT_EQ(decision.kind, DropKind::Door);
        EXPECT_EQ(decision.fingerprint, "f");
    }

    TEST(DecideDrop, OtherDoorsRefuse)
    {
        for (const PeerView& peer : {Peer(PeerState::Online, false), Peer(PeerState::Off, true), Peer(PeerState::Asleep, true),
                 Peer(PeerState::Unreachable, true), Peer(PeerState::Online, true, true)})
        {
            EXPECT_EQ(DecideDrop(&peer, {}).kind, DropKind::Refused);
        }
    }

    TEST(DecideDrop, AnotherComputersRoomTakesItAnywhere)
    {
        const DropDecision decision = DecideDrop(nullptr, "room");
        EXPECT_EQ(decision.kind, DropKind::Room);
        EXPECT_EQ(decision.fingerprint, "room");
    }

    TEST(DecideDrop, ADoorBeatsTheRoomAndTheFloorJoinsTheWorld)
    {
        const PeerView peer = Peer(PeerState::Online, true);
        EXPECT_EQ(DecideDrop(&peer, "room").kind, DropKind::Door);
        EXPECT_EQ(DecideDrop(nullptr, {}).kind, DropKind::World);
    }

    TEST(DropHint, SaysWhatHappensOrWhyNot)
    {
        EXPECT_EQ(DropHint(Peer(PeerState::Online, true), true, 0), "Drop to send");
        EXPECT_EQ(DropHint(Peer(PeerState::Online, true), true, 1), "Send 1 file");
        EXPECT_EQ(DropHint(Peer(PeerState::Online, true), true, 4), "Send 4 files");
        EXPECT_EQ(DropHint(Peer(PeerState::Online, false), false, 2), "Pair first");
        EXPECT_EQ(DropHint(Peer(PeerState::Off, true), false, 2), "Cannot send now");
        EXPECT_EQ(DropHint(Peer(PeerState::Online, true, true), false, 2), "Already here");
    }

    TEST(DecideDrop, AScreenTakesImagesInsteadOfTheDoor)
    {
        const PeerView peer = Peer(PeerState::Online, true);
        const DropDecision decision = DecideDrop(&peer, "room", true);
        EXPECT_EQ(decision.kind, DropKind::Show);
        EXPECT_EQ(decision.fingerprint, "f");
        EXPECT_TRUE(decision.screen);
        EXPECT_FALSE(DecideDrop(&peer, {}).screen);
    }

    TEST(DecideDrop, AScreenThatCannotShowRefuses)
    {
        for (const PeerView& peer : {Peer(PeerState::Online, false), Peer(PeerState::Off, true), Peer(PeerState::Online, true, true)})
        {
            const DropDecision decision = DecideDrop(&peer, "room", true);
            EXPECT_EQ(decision.kind, DropKind::Refused);
            EXPECT_TRUE(decision.screen);
            EXPECT_EQ(decision.fingerprint, "f");
        }
        const DropDecision missing = DecideDrop(nullptr, "room", true);
        EXPECT_EQ(missing.kind, DropKind::Refused);
        EXPECT_TRUE(missing.screen);
        EXPECT_TRUE(missing.fingerprint.empty());
    }

    TEST(ShowHint, SaysWhatADropWouldShowOrWhyNot)
    {
        const PeerView online = Peer(PeerState::Online, true);
        EXPECT_EQ(ShowHint(online, true, 0, true), "Drop to show");
        EXPECT_EQ(ShowHint(online, true, 1, true), "Show 1 file");
        EXPECT_EQ(ShowHint(online, true, 2, true), "Show 2 files");
        EXPECT_EQ(ShowHint(online, false, 2, false), "Images and videos");
        EXPECT_EQ(ShowHint(Peer(PeerState::Online, true, true), false, 1, true), "Already here");
        EXPECT_EQ(ShowHint(Peer(PeerState::Online, false), false, 1, true), "Pair first");
        EXPECT_EQ(ShowHint(Peer(PeerState::Off, true), false, 1, true), "Cannot show now");
    }

    TEST(ShowableDrop, OnlyRegularImageAndVideoFiles)
    {
        EXPECT_TRUE(ShowableDrop({}));
        TestSupport::TempDir dir;
        dir.MakeFile("photo.png", "x");
        dir.MakeFile("clip.mp4", "x");
        dir.MakeFile("notes.txt", "x");
        dir.MakeFolder("album");
        dir.MakeFile("clip.srt", "1");
        EXPECT_TRUE(ShowableDrop({PathUri(dir / "photo.png"), PathUri(dir / "clip.mp4")}));
        EXPECT_TRUE(ShowableDrop({PathUri(dir / "clip.mp4"), PathUri(dir / "clip.srt")}));
        EXPECT_FALSE(ShowableDrop({PathUri(dir / "clip.srt")}));
        EXPECT_FALSE(ShowableDrop({PathUri(dir / "photo.png"), PathUri(dir / "notes.txt")}));
        EXPECT_FALSE(ShowableDrop({PathUri(dir / "album")}));
        EXPECT_FALSE(ShowableDrop({"https://example.com/a.png"}));
    }
}
