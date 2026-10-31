#include "DropTarget.h"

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
}
