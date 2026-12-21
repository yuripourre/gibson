#include "Net.h"
#include "PeerBook.h"
#include "DeviceName.h"
#include "PeerTable.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        const std::string Me(PeerIdChars, '5');
        const std::string Low(PeerIdChars, '1');
        const std::string High(PeerIdChars, '9');
        constexpr uint32_t Address = 0xC0A80164;

        Beacon BeaconFrom(const std::string& fingerprint, const std::string& name = "ana")
        {
            Beacon beacon;
            beacon.fingerprint = fingerprint;
            beacon.port = 4000;
            beacon.name = name;
            return beacon;
        }

        PeerTable PairedTable()
        {
            PeerTable table;
            table.SetSelf(Me);
            table.Remember({High, "ana", "192.168.1.100", 0}, 0);
            return table;
        }

        PeerState StateOf(const PeerTable& table, const std::string& fingerprint)
        {
            for (const PeerView& view : table.Views())
            {
                if (view.fingerprint == fingerprint)
                {
                    return view.state;
                }
            }
            return PeerState::Off;
        }
    }

    TEST(PeerTable, IgnoresItsOwnBeacon)
    {
        PeerTable table;
        table.SetSelf(Me);
        EXPECT_FALSE(table.OnBeacon(BeaconFrom(Me), Address, 1));
        EXPECT_TRUE(table.Views().empty());
    }

    TEST(PeerTable, StrangersAppearUnpairedAndExpireAfterMissedBeacons)
    {
        PeerTable table;
        table.SetSelf(Me);
        EXPECT_TRUE(table.OnBeacon(BeaconFrom(Low), Address, 0));
        ASSERT_EQ(table.Views().size(), 1u);
        EXPECT_EQ(table.Views()[0].state, PeerState::Unpaired);
        EXPECT_FALSE(table.Tick(60));
        EXPECT_TRUE(table.Tick(200));
        EXPECT_TRUE(table.Views().empty());
    }

    TEST(PeerTable, GoodbyeRemovesAnUnpairedDoor)
    {
        PeerTable table;
        table.SetSelf(Me);
        table.OnBeacon(BeaconFrom(Low), Address, 0);
        Beacon bye = BeaconFrom(Low);
        bye.goodbye = true;
        EXPECT_TRUE(table.OnBeacon(bye, Address, 1));
        EXPECT_TRUE(table.Views().empty());
    }

    TEST(PeerTable, AGoodbyeFromAnotherAddressLeavesAnUnpairedDoor)
    {
        PeerTable table;
        table.SetSelf(Me);
        table.OnBeacon(BeaconFrom(Low), Address, 0);
        Beacon bye = BeaconFrom(Low);
        bye.goodbye = true;
        EXPECT_FALSE(table.OnBeacon(bye, Address + 1, 1));
        EXPECT_EQ(table.Views().size(), 1u);
    }

    TEST(PeerTable, ALinkedPeerKeepsItsLinksAddressWhateverBeaconsSay)
    {
        PeerTable table = PairedTable();
        table.OnLinkUp(High, 1, "::ffff:192.168.1.100");
        // Someone else broadcasts its fingerprint from their own address.
        EXPECT_FALSE(table.OnBeacon(BeaconFrom(High), Address + 7, 2));
        std::string address;
        uint16_t port = 0;
        ASSERT_TRUE(table.Views().size() == 1);
        EXPECT_EQ(table.Views()[0].address, "192.168.1.100");
        // Its own beacons still count.
        table.OnBeacon(BeaconFrom(High), Address, 3);
        ASSERT_TRUE(table.Where(High, address, port));
        EXPECT_EQ(address, "192.168.1.100");
        EXPECT_EQ(port, 4000);
    }

    TEST(PeerTable, ALinkFromANewAddressMovesThePeer)
    {
        PeerTable table = PairedTable();
        EXPECT_TRUE(table.OnLinkUp(High, 1, "192.168.1.120"));
        EXPECT_EQ(table.Views()[0].address, "192.168.1.120");
    }

    TEST(PeerTable, ABroadcastGoodbyeCannotTurnOffAPairedPeer)
    {
        PeerTable table = PairedTable();
        table.OnLinkUp(High, 1);
        Beacon bye = BeaconFrom(High);
        bye.goodbye = true;
        table.OnBeacon(bye, Address, 2);
        EXPECT_EQ(StateOf(table, High), PeerState::Online);
        table.OnGoodbye(High, false, 3);
        EXPECT_EQ(StateOf(table, High), PeerState::Off);
    }

    TEST(PeerTable, RememberedPeersLookThenGiveUp)
    {
        PeerTable table = PairedTable();
        EXPECT_EQ(StateOf(table, High), PeerState::Looking);
        EXPECT_FALSE(table.Tick(5));
        EXPECT_TRUE(table.Tick(20));
        EXPECT_EQ(StateOf(table, High), PeerState::Unreachable);
    }

    TEST(PeerTable, ALinkMakesItOnlineAndASilentDropUnreachable)
    {
        PeerTable table = PairedTable();
        table.OnLinkUp(High, 1);
        EXPECT_EQ(StateOf(table, High), PeerState::Online);
        table.OnLinkDown(High, 2);
        EXPECT_EQ(StateOf(table, High), PeerState::Unreachable);
    }

    TEST(PeerTable, AGoodbyeSurvivesTheLinkClosing)
    {
        PeerTable table = PairedTable();
        table.OnLinkUp(High, 1);
        table.OnGoodbye(High, true, 2);
        table.OnLinkDown(High, 3);
        EXPECT_EQ(StateOf(table, High), PeerState::Asleep);
    }

    TEST(PeerTable, ABeaconBringsBackAPeerThatWasOff)
    {
        PeerTable table = PairedTable();
        table.OnLinkUp(High, 1);
        table.OnGoodbye(High, false, 2);
        table.OnLinkDown(High, 3);
        table.OnBeacon(BeaconFrom(High), Address, 100);
        EXPECT_EQ(StateOf(table, High), PeerState::Looking);
        table.OnLinkUp(High, 101);
        EXPECT_EQ(StateOf(table, High), PeerState::Online);
    }

    TEST(PeerTable, HearingItButNotReachingItIsCannotConnect)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(High), Address, 10);
        table.OnDialFailed(High, 11);
        EXPECT_EQ(StateOf(table, High), PeerState::CannotConnect);
    }

    TEST(PeerTable, NotHearingItAndNotReachingItIsUnreachable)
    {
        PeerTable table = PairedTable();
        table.OnDialFailed(High, 11);
        EXPECT_EQ(StateOf(table, High), PeerState::Unreachable);
    }

    TEST(PeerTable, TheLowerFingerprintDialsFirstAndTheOtherWaits)
    {
        PeerTable table;
        table.SetSelf(Me);
        table.Remember({Low, "ana", "192.168.1.100", 0}, 0);
        table.OnBeacon(BeaconFrom(Low), Address, 0);
        // Mine is higher than Low's: wait for them.
        EXPECT_TRUE(table.DialCandidates(1).empty());
        EXPECT_EQ(table.DialCandidates(7).size(), 1u);

        PeerTable other = PairedTable();
        other.OnBeacon(BeaconFrom(High), Address, 0);
        EXPECT_EQ(other.DialCandidates(1).size(), 1u);
    }

    TEST(PeerTable, DialsBackOffAfterAFailure)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(High), Address, 0);
        table.OnDialStarted(High);
        EXPECT_TRUE(table.DialCandidates(1).empty());
        table.OnDialFailed(High, 1);
        EXPECT_TRUE(table.DialCandidates(2).empty());
        EXPECT_EQ(table.DialCandidates(6).size(), 1u);
    }

    TEST(PeerTable, ShowsStatsOnlyForPairedPeers)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(Low), Address, 0);
        PeerStats stats;
        stats.cpuPercent = 40;
        EXPECT_FALSE(table.OnStats(Low, stats, 1));
        EXPECT_TRUE(table.OnStats(High, stats, 1));
        EXPECT_FALSE(table.OnStats(High, stats, 2));
        for (const PeerView& view : table.Views())
        {
            if (view.fingerprint == High)
            {
                EXPECT_EQ(view.stats.cpuPercent, 40);
                EXPECT_TRUE(view.stats.known);
            }
        }
    }

    TEST(PeerTable, OrdersPairedBeforeUnpairedAndSeparatesClashingNames)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(Low, "zed"), Address, 0);
        table.OnBeacon(BeaconFrom(std::string(PeerIdChars, '2'), "zed"), Address + 1, 0);
        const auto views = table.Views();
        ASSERT_EQ(views.size(), 3u);
        EXPECT_EQ(views[0].fingerprint, High);
        EXPECT_NE(views[1].name, views[2].name);
        EXPECT_EQ(views[1].name.rfind("zed ", 0), 0u);
    }

    TEST(PeerTable, ForgettingAStrangerStillHeardMakesItUnpairedAgain)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(High), Address, 5);
        table.Forget(High);
        EXPECT_EQ(StateOf(table, High), PeerState::Unpaired);
        EXPECT_FALSE(table.Paired(High));
    }

    TEST(PeerBook, RoundTripsPairedAndBlocked)
    {
        PeerBook book("/nonexistent/peers.ini");
        book.Pair({High, "Ana's PC", "192.168.1.100", 1234});
        book.Block(Low);
        PeerBook loaded("/nonexistent/peers.ini");
        loaded.Parse(book.Serialize());
        ASSERT_EQ(loaded.Paired().size(), 1u);
        EXPECT_EQ(loaded.Paired()[0].name, "Ana's PC");
        EXPECT_EQ(loaded.Paired()[0].address, "192.168.1.100");
        EXPECT_TRUE(loaded.IsBlocked(Low));
        EXPECT_TRUE(loaded.IsPaired(High));
        loaded.Forget(High);
        EXPECT_FALSE(loaded.IsPaired(High));
    }

    TEST(PeerBook, TheSshPortAndAccountOfAPairedComputerSurviveARestart)
    {
        PeerBook book("/nonexistent/peers.ini");
        book.Pair({High, "Server", "203.0.113.7", 1234, "gibson", 2222});
        PeerBook loaded("/nonexistent/peers.ini");
        loaded.Parse(book.Serialize());
        ASSERT_EQ(loaded.Paired().size(), 1u);
        EXPECT_EQ(loaded.Paired()[0].port, 2222);
        EXPECT_EQ(loaded.Paired()[0].user, "gibson");
        // A remembered computer can be dialed before any beacon is heard from it.
        PeerTable table;
        table.Remember(loaded.Paired()[0], 0);
        std::string address;
        uint16_t port = 0;
        EXPECT_TRUE(table.Where(High, address, port));
        EXPECT_EQ(address, "203.0.113.7");
        EXPECT_EQ(port, 2222);
    }

    TEST(PeerBook, PairingUnblocks)
    {
        PeerBook book("/nonexistent/peers.ini");
        book.Block(High);
        book.Pair({High, "x", "", 0});
        EXPECT_FALSE(book.IsBlocked(High));
    }

    TEST(PeerTable, ANameLosesItsOnHostSuffix)
    {
        EXPECT_EQ(WithoutHost("Lingbo on fedora"), "Lingbo");
        EXPECT_EQ(WithoutHost("Conan on fedora"), "Conan");
        EXPECT_EQ(WithoutHost("Studio on the roof"), "Studio on the roof");
        EXPECT_EQ(WithoutHost("Lingbo"), "Lingbo");
        EXPECT_EQ(WithoutHost(" on x"), " on x");
        PeerTable table = PairedTable();
        table.MarkPaired(High, "Lingbo on fedora", 1);
        EXPECT_EQ(table.NameOf(High), "Lingbo");
    }

    TEST(PeerTable, ALinkThatAnswersButNeverBeaconsIsUnreachableUntilItDoes)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(High), Address, 0);
        table.OnLinkUp(High, 1);
        EXPECT_EQ(StateOf(table, High), PeerState::Online);
        EXPECT_FALSE(table.Tick(30));
        EXPECT_TRUE(table.Tick(500));
        EXPECT_EQ(StateOf(table, High), PeerState::Unreachable);
        EXPECT_TRUE(table.OnBeacon(BeaconFrom(High), Address, 501));
        EXPECT_EQ(StateOf(table, High), PeerState::Online);
    }

    TEST(PeerTable, AFrozenPeersLinkIsReportedOnceSoItCanBeCutAndRedialed)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(High), Address, 0);
        table.OnLinkUp(High, 1);
        std::vector<std::string> frozen;
        EXPECT_FALSE(table.Tick(30, &frozen));
        EXPECT_TRUE(frozen.empty());
        EXPECT_TRUE(table.Tick(500, &frozen));
        ASSERT_EQ(frozen.size(), 1u);
        EXPECT_EQ(frozen[0], High);
        table.OnLinkDown(High, 500);
        EXPECT_NE(StateOf(table, High), PeerState::Online);
        EXPECT_FALSE(table.Tick(501, &frozen));
        EXPECT_EQ(frozen.size(), 1u);
    }

    TEST(PeerTable, APeerHeardOnlyOverItsLinkStaysOnline)
    {
        // A computer on another network (it added us by address): its beacons never
        // reach us, but its link is up, and that is enough.
        PeerTable table = PairedTable();
        ASSERT_TRUE(table.OnLinkUp(High, 1, "203.0.113.7"));
        table.Tick(1000);
        EXPECT_EQ(StateOf(table, High), PeerState::Online);
    }

    TEST(PeerTable, ABeaconedPeerWhoseBeaconsStopIsUnreachableThoughLinked)
    {
        PeerTable table = PairedTable();
        table.OnBeacon(BeaconFrom(High), Address, 1);
        table.OnLinkUp(High, 1, "192.168.1.100");
        table.Tick(1000);
        EXPECT_EQ(StateOf(table, High), PeerState::Unreachable);
    }

    TEST(PeerTable, AnIslandPlaceIsRememberedAndShown)
    {
        PeerTable table = PairedTable();
        ASSERT_TRUE(table.SetIslandPlace(High, -3.5f, 9.0f));
        const std::vector<KnownPeer> known = table.Known();
        ASSERT_EQ(known.size(), 1u);
        EXPECT_TRUE(known[0].hasIsland);
        EXPECT_FLOAT_EQ(known[0].islandX, -3.5f);
        EXPECT_FLOAT_EQ(known[0].islandZ, 9.0f);
        const std::vector<PeerView> views = table.Views();
        ASSERT_FALSE(views.empty());
        EXPECT_TRUE(views[0].hasIsland);
        EXPECT_FLOAT_EQ(views[0].islandX, -3.5f);
        EXPECT_FLOAT_EQ(views[0].islandZ, 9.0f);
        // Remember without a place keeps the one already set.
        table.Remember({High, "ana", "192.168.1.100", 1}, 1);
        EXPECT_TRUE(table.Views()[0].hasIsland);
        EXPECT_FLOAT_EQ(table.Views()[0].islandX, -3.5f);
    }
}
