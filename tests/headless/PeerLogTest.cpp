#include "PeerLog.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        PeerView Peer(const std::string& fingerprint, const std::string& name, bool paired, PeerState state)
        {
            PeerView peer;
            peer.fingerprint = fingerprint;
            peer.name = name;
            peer.paired = paired;
            peer.state = state;
            peer.address = "192.168.1.20";
            peer.port = 40211;
            return peer;
        }
    }

    TEST(PeerLog, ThisComputerIsNeverLogged)
    {
        PeerMarks marks;
        PeerView self = Peer("00", "me", false, PeerState::Online);
        self.self = true;
        EXPECT_TRUE(PeerChanges(marks, {self}).empty());
    }

    TEST(PeerLog, AComputerFirstHeardGetsOneLine)
    {
        PeerMarks marks;
        const auto lines = PeerChanges(marks, {Peer("aa", "studio", false, PeerState::Unpaired)});
        ASSERT_EQ(lines.size(), 1u);
        EXPECT_NE(lines[0].find("“studio”"), std::string::npos);
        EXPECT_NE(lines[0].find("not paired"), std::string::npos);
        // Heard again, nothing changed: nothing said.
        EXPECT_TRUE(PeerChanges(marks, {Peer("aa", "studio", false, PeerState::Unpaired)}).empty());
    }

    TEST(PeerLog, PairingAndGoingOfflineAreSaid)
    {
        PeerMarks marks;
        PeerChanges(marks, {Peer("aa", "studio", false, PeerState::Unpaired)});
        auto lines = PeerChanges(marks, {Peer("aa", "studio", true, PeerState::Online)});
        ASSERT_EQ(lines.size(), 2u);
        EXPECT_NE(lines[0].find("now paired"), std::string::npos);
        EXPECT_NE(lines[1].find("online at 192.168.1.20:40211"), std::string::npos);

        lines = PeerChanges(marks, {Peer("aa", "studio", true, PeerState::Off)});
        ASSERT_EQ(lines.size(), 1u);
        EXPECT_NE(lines[0].find("is off"), std::string::npos);
    }

    TEST(PeerLog, StatsAloneSayNothing)
    {
        PeerMarks marks;
        PeerChanges(marks, {Peer("aa", "studio", true, PeerState::Online)});
        PeerView busier = Peer("aa", "studio", true, PeerState::Online);
        busier.stats.known = true;
        busier.stats.cpuPercent = 90;
        EXPECT_TRUE(PeerChanges(marks, {busier}).empty());
    }

    TEST(PeerLog, NamesAreCleanedForTheJournal)
    {
        PeerMarks marks;
        const auto lines = PeerChanges(marks, {Peer("aa", "evil\nFAKE LINE", false, PeerState::Unpaired)});
        ASSERT_EQ(lines.size(), 1u);
        EXPECT_EQ(lines[0].find('\n'), std::string::npos);
    }
}
