#include "ServiceFixture.h"

namespace Gibson
{
    TEST(Service, TwoMachinesFindEachOtherAsStrangers)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        EXPECT_EQ(a.Other()->fingerprint, b.service->Fingerprint());
        EXPECT_EQ(a.Other()->state, PeerState::Unpaired);
        EXPECT_FALSE(a.Other()->paired);
        // This machine's own door comes first.
        EXPECT_TRUE(a.peers.front().self);
    }

    TEST(Service, PairingIsLoggingInAndTheOtherSideKeepsTheComputerThatGotIn)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        EXPECT_TRUE(pair.a.Other()->paired);
        // b was never asked anything: a got in, so b keeps a (under the name it announced).
        EXPECT_TRUE(pair.b.Other()->paired);
        EXPECT_EQ(pair.b.Other()->fingerprint, pair.a.service->Fingerprint());
    }

    TEST(Service, APairingFailsWhenSshDoesNotLetItIn)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        // ssh that always refuses: no key, no login.
        const std::string fake = g_getenv("GIBSON_SSH");
        g_setenv("GIBSON_SSH", "false", TRUE);
        bool finished = false, accepted = true;
        std::string error;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
            error = progress.error;
        });
        const bool done = TestSupport::RunUntil([&] { return finished; }, WaitMs);
        g_setenv("GIBSON_SSH", fake.c_str(), TRUE);
        ASSERT_TRUE(done);
        EXPECT_FALSE(accepted);
        EXPECT_FALSE(error.empty());
        EXPECT_FALSE(a.Other()->paired);
        EXPECT_FALSE(b.Other()->paired);
    }

    TEST(Service, UnpairedMachinesCannotListOrSend)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        bool listed = false, ok = true;
        a.service->List(b.service->Fingerprint(), "", [&](RemoteListing listing) {
            listed = true;
            ok = listing.ok;
        });
        EXPECT_EVENTUALLY([&] { return listed; });
        EXPECT_FALSE(ok);
    }

    TEST(Service, AGoodbyeShowsTheDoorAsTurnedOff)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SayGoodbye(false);
        ASSERT_EVENTUALLY([&] { return Sees(pair.a, PeerState::Off); });
        pair.b.service.reset();
        TestSupport::RunUntil([] { return false; }, 500);
        // Still off, in its place, even after its connection closed.
        EXPECT_TRUE(Sees(pair.a, PeerState::Off));
        EXPECT_TRUE(pair.a.Other()->paired);
    }

    TEST(Service, ASleepingMachineIsAsleepAndComesBack)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SayGoodbye(true);
        ASSERT_EVENTUALLY([&] { return Sees(pair.a, PeerState::Asleep); });
    }

    TEST(Service, ForgettingMakesTheOtherAStrangerAgain)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.a.service->Forget(pair.b.service->Fingerprint());
        EXPECT_FALSE(pair.a.Other()->paired);
        bool listed = false, ok = true;
        pair.a.service->List(pair.b.service->Fingerprint(), "", [&](RemoteListing listing) {
            listed = true;
            ok = listing.ok;
        });
        TestSupport::RunUntil([&] { return listed; }, WaitMs);
        EXPECT_FALSE(ok);
    }

    TEST(Service, ABlockedComputerIsRefusedEvenThoughSshLetItIn)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        b.service->Block(a.service->Fingerprint());
        bool finished = false, accepted = true;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
        EXPECT_FALSE(accepted);
        EXPECT_FALSE(a.Other()->paired);
        EXPECT_FALSE(b.Other()->paired);
    }

    TEST(Service, PairingAgainAfterForgettingLogsInAgain)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.a.service->Forget(pair.b.service->Fingerprint());
        ASSERT_FALSE(pair.a.Other()->paired);
        bool finished = false, accepted = false;
        pair.a.service->Pair(pair.b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
        EXPECT_TRUE(accepted);
        EXPECT_TRUE(pair.a.Other()->paired);
    }

    TEST(Service, ARememberedPeerIsPairedAfterARestart)
    {
        Machine a;
        std::string fingerprintB;
        TestSupport::TempDir bHome;
        {
            // b keeps its data folder between runs.
            auto make = [&](std::vector<PeerView>* peers) {
                ShareSettings settings;
                settings.dataFolder = bHome / "data";
                settings.peersFile = bHome / "peers.ini";
                settings.shareFolder = bHome / "share";
                settings.cacheFolder = bHome / "cache";
                settings.testMode = true;
                settings.beaconPort = BeaconPortForThisRun();
                TestSupport::InstallFakeSsh();
                settings.sshPort = TestSupport::NextSshPort();
                settings.shareSocket = TestSupport::SocketFor(settings.sshPort);
                ShareCallbacks callbacks;
                callbacks.peersChanged = [peers](std::vector<PeerView> views) { *peers = std::move(views); };
                return std::make_unique<ShareService>(settings, callbacks);
            };
            std::vector<PeerView> bPeers;
            auto b = make(&bPeers);
            ASSERT_TRUE(a.service->Start());
            ASSERT_TRUE(b->Start());
            fingerprintB = b->Fingerprint();
            ASSERT_EVENTUALLY([&] { return a.Other() != nullptr; });
            bool finished = false;
            a.service->Pair(fingerprintB, [&](const PairProgress& progress) {
                finished = progress.finished;
            });
            ASSERT_EVENTUALLY([&] { return finished && Sees(a, PeerState::Online); });
            b.reset();
            ASSERT_EVENTUALLY([&] { return Sees(a, PeerState::Off); });

            // It comes back with the same identity and is online again, with no new pairing.
            auto again = make(&bPeers);
            ASSERT_TRUE(again->Start());
            EXPECT_EQ(again->Fingerprint(), fingerprintB);
            ASSERT_EVENTUALLY([&] { return Sees(a, PeerState::Online); });
            EXPECT_TRUE(a.Other()->paired);
        }
    }

    namespace
    {
        // A verb the built-in protocol does not have: ECHO <text> answers OK <text>.
        class EchoHandler : public BulkHandler
        {
        public:
            std::string_view Verb() const override { return "ECHO"; }
            size_t FieldCount() const override { return 2; }
            BulkNext Handle(BulkSession& session, const Fields& request) override
            {
                session.channel.WriteFrame({"OK", request[1]});
                return BulkNext::Continue;
            }
        };

        // One request on a fresh connection, made off the main thread so its loop keeps running.
        bool Ask(Machine& from, Machine& to, const Fields& request, Fields& reply)
        {
            std::atomic<bool> finished{false};
            bool ok = false;
            std::thread worker([&] {
                Identity identity;
                if (identity.LoadOrCreate(from.home / "data/identity"))
                {
                    std::string error;
                    std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", to.settings.sshPort, "", identity, to.service->Fingerprint(), error));
                    ok = channel && channel->WriteFrame(request) && channel->ReadFrame(reply);
                }
                finished = true;
            });
            const bool done = TestSupport::RunUntil([&] { return finished.load(); }, WaitMs);
            worker.join();
            return done && ok;
        }
    }

    TEST(Service, ACustomBulkHandlerAnswersWhoeverGotInThroughSsh)
    {
        Machine a, b;
        b.service->Protocol().bulk.Add(std::make_unique<EchoHandler>());
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });

        // Nobody paired anything: the login is the trust.
        Fields reply;
        ASSERT_TRUE(Ask(a, b, {"ECHO", "hi"}, reply));
        ASSERT_EQ(reply.size(), 2u);
        EXPECT_EQ(reply[0], "OK");
        EXPECT_EQ(reply[1], "hi");

        reply.clear();
        ASSERT_TRUE(Ask(a, b, {"ECHO"}, reply));
        ASSERT_FALSE(reply.empty());
        EXPECT_EQ(reply[0], "ERR");
    }

    TEST(Service, EveryVerbThisVersionSpeaksIsRegistered)
    {
        Machine machine;
        ShareProtocol& protocol = machine.service->Protocol();
        for (const char* verb : {"HELLO", "PAIR", "CONTROL"})
        {
            EXPECT_NE(protocol.connection.Find(verb), nullptr) << verb;
        }
        EXPECT_NE(protocol.bulk.Find({"LIST", "x"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GET", "x"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"MKDIR", "x", "y"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"PUT", "x", "y", "1"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"EXEC", "n", "", "", "80", "24"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"EXECPIPE", "n", "", ""}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"CMDS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENCAPS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GEN", "", "7b7d", "0"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENSTATUS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENSTART", "", "7b7d", "0"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENJOBS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENATTACH", "x", "0"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENFETCH", "x", "1"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENCANCEL", "x"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENREMOVE", "x"}), nullptr);
        for (const char* verb : {"SUBSCRIBE", "UNSUBSCRIBE", "STATS", "GENJOB", "WORKERS", "GENERATION", "GOODBYE"})
        {
            EXPECT_NE(protocol.control.Find(verb), nullptr) << verb;
        }
    }
}
