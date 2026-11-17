#include "ShareService.h"

#include "MainLoop.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <glib/gstdio.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr int WaitMs = 15000;

        // One machine: its own folders and callbacks, two of them in one process.
        struct Machine
        {
            TestSupport::TempDir home;
            std::vector<PeerView> peers;
            std::vector<PairPrompt> prompts;
            bool accept{true};
            std::vector<std::string> receivedFrom;
            std::vector<bool> watched;
            std::vector<std::string> remoteRuns;
            std::vector<std::string> updates;
            std::vector<std::string> generating;
            std::vector<std::string> genProgress;
            std::vector<std::string> genEnded;
            // The other computer's job, each time its view changed while one ran.
            std::vector<PeerGenJob> genSeen;
            // This computer's own job, each time its view changed while one ran.
            std::vector<PeerGenJob> ownJobSeen;
            std::atomic<bool> sawGenProgress{false};
            std::unique_ptr<ShareService> service;

            explicit Machine(bool remoteCommands = true, UpdatePolicy updatePolicy = UpdatePolicy::Ask,
                const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweak = {})
            {
                home.MakeFolder("share");
                ShareSettings settings;
                settings.dataFolder = home / "data";
                settings.peersFile = home / "peers.ini";
                settings.shareFolder = home / "share";
                settings.cacheFolder = home / "cache";
                settings.testMode = true;
                settings.remoteCommands = remoteCommands;
                settings.commandScopes = false;
                settings.updatePolicy = updatePolicy;
                settings.updateFolder = home / "update";
                settings.genFolder = home / "gen";
                if (tweak)
                {
                    tweak(settings, home);
                }
                ShareCallbacks callbacks;
                callbacks.generating = [this](const std::string& sender, const std::string& label) { generating.push_back(sender + ":" + label); };
                callbacks.updateReceived = [this](const std::string& sender, const std::string& archive, bool needsApproval) {
                    updates.push_back(sender + ":" + archive + ":" + (needsApproval ? "ask" : "auto"));
                };
                callbacks.remoteRun = [this](const std::string& sender, const std::string& name) { remoteRuns.push_back(sender + ":" + name); };
                callbacks.genProgress = [this](const std::string& sender, const std::string& label, float progress, const std::string& message) {
                    genProgress.push_back(sender + ":" + label + ":" + std::to_string(static_cast<int>(progress * 100)) + ":" + message);
                };
                callbacks.genEnded = [this](const std::string& sender, const std::string& label, const std::string& outcome) {
                    genEnded.push_back(sender + ":" + label + ":" + outcome);
                };
                callbacks.peersChanged = [this](std::vector<PeerView> views) {
                    peers = std::move(views);
                    for (const PeerView& view : peers)
                    {
                        if (view.self && view.gen.running)
                        {
                            ownJobSeen.push_back(view.gen);
                        }
                        if (!view.self && view.gen.running)
                        {
                            genSeen.push_back(view.gen);
                            sawGenProgress = sawGenProgress || view.gen.progress >= 0;
                        }
                    }
                };
                callbacks.askPairing = [this](const PairPrompt& prompt, std::function<void(bool)> answer) {
                    prompts.push_back(prompt);
                    answer(accept);
                };
                callbacks.received = [this](const std::string& sender, int count, const std::string&) {
                    receivedFrom.push_back(sender + ":" + std::to_string(count));
                };
                callbacks.watchedChanged = [this](bool watching) { watched.push_back(watching); };
                service = std::make_unique<ShareService>(settings, callbacks);
            }

            const PeerView* Other() const
            {
                for (const PeerView& view : peers)
                {
                    if (!view.self)
                    {
                        return &view;
                    }
                }
                return nullptr;
            }
        };

        bool Sees(const Machine& machine, PeerState state)
        {
            const PeerView* other = machine.Other();
            return other && other->state == state;
        }

        // Two machines that have found each other and paired.
        struct PairedPair
        {
            Machine a, b;
            explicit PairedPair(UpdatePolicy policyOfB = UpdatePolicy::Ask)
                : b{true, policyOfB}
            {
                EXPECT_TRUE(a.service->Start());
                EXPECT_TRUE(b.service->Start());
            }
            // b (and a) set up by a tweak of their settings.
            explicit PairedPair(const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweakB,
                const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweakA = {})
                : a{true, UpdatePolicy::Ask, tweakA}
                , b{true, UpdatePolicy::Ask, tweakB}
            {
                EXPECT_TRUE(a.service->Start());
                EXPECT_TRUE(b.service->Start());
            }
            bool Pair()
            {
                if (!TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs))
                {
                    return false;
                }
                bool finished = false, accepted = false;
                a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
                    finished = progress.finished;
                    accepted = progress.accepted;
                });
                return TestSupport::RunUntil([&] { return finished; }, WaitMs) && accepted &&
                       TestSupport::RunUntil([&] { return Sees(a, PeerState::Online) && Sees(b, PeerState::Online); }, WaitMs);
            }
        };
    }

    TEST(Service, TwoMachinesFindEachOtherAsStrangers)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        EXPECT_EQ(a.Other()->fingerprint, b.service->Fingerprint());
        EXPECT_EQ(a.Other()->state, PeerState::Unpaired);
        EXPECT_FALSE(a.Other()->paired);
        // This machine's own door comes first.
        EXPECT_TRUE(a.peers.front().self);
    }

    TEST(Service, PairingNeedsBothSidesAndShowsTheSameCode)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        ASSERT_EQ(pair.b.prompts.size(), 1u);
        EXPECT_EQ(pair.b.prompts[0].code, PairingCode(pair.a.service->Fingerprint(), pair.b.service->Fingerprint()));
        EXPECT_TRUE(pair.a.Other()->paired);
        EXPECT_TRUE(pair.b.Other()->paired);
    }

    TEST(Service, ADeclinedPairingStaysUnpaired)
    {
        Machine a, b;
        b.accept = false;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        bool finished = false, accepted = true;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        EXPECT_FALSE(accepted);
        EXPECT_FALSE(a.Other()->paired);
        EXPECT_FALSE(b.Other()->paired);
    }

    TEST(Service, UnpairedMachinesCannotListOrSend)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        bool listed = false, ok = true;
        a.service->List(b.service->Fingerprint(), "", [&](RemoteListing listing) {
            listed = true;
            ok = listing.ok;
        });
        EXPECT_TRUE(TestSupport::RunUntil([&] { return listed; }, WaitMs));
        EXPECT_FALSE(ok);
    }

    TEST(Service, PairedMachinesBrowseDownloadAndSend)
    {
        PairedPair pair;
        pair.b.home.MakeFile("share/hello.txt", "hello world");
        pair.b.home.MakeFolder("share/docs");
        pair.b.home.MakeFile("share/.hidden", "no");
        ASSERT_TRUE(pair.Pair());

        RemoteListing listing;
        bool listed = false;
        pair.a.service->List(pair.b.service->Fingerprint(), "", [&](RemoteListing result) {
            listing = std::move(result);
            listed = true;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return listed; }, WaitMs));
        ASSERT_TRUE(listing.ok) << listing.error;
        std::vector<std::string> names;
        for (const RemoteItem& item : listing.items)
        {
            names.push_back(item.name);
        }
        std::sort(names.begin(), names.end());
        EXPECT_EQ(names, (std::vector<std::string>{"docs", "hello.txt"}));

        std::string path;
        bool fetched = false, fetchOk = false;
        pair.a.service->Fetch(pair.b.service->Fingerprint(), "hello.txt", [&](bool ok, const std::string& result) {
            fetched = true;
            fetchOk = ok;
            path = result;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return fetched; }, WaitMs));
        ASSERT_TRUE(fetchOk) << path;
        g_autofree char* contents = nullptr;
        ASSERT_TRUE(g_file_get_contents(path.c_str(), &contents, nullptr, nullptr));
        EXPECT_STREQ(contents, "hello world");

        // The traversal an attacker would try is refused before it leaves.
        bool escaped = false, escapeOk = true;
        pair.a.service->Fetch(pair.b.service->Fingerprint(), "../../etc/passwd", [&](bool ok, const std::string&) {
            escaped = true;
            escapeOk = ok;
        });
        EXPECT_TRUE(escaped);
        EXPECT_FALSE(escapeOk);

        // Send a file and a folder into b's Received/<a's name>.
        pair.a.home.MakeFile("one.txt", "1");
        pair.a.home.MakeFolder("trip/day1");
        pair.a.home.MakeFile("trip/day1/p.txt", "photo");
        SendProgress last;
        pair.a.service->Send(pair.b.service->Fingerprint(), {pair.a.home / "one.txt", pair.a.home / "trip"},
            [&](const SendProgress& progress) { last = progress; });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return last.finished; }, WaitMs));
        ASSERT_TRUE(last.ok) << last.error;
        const std::string sender = ShareFs::SafeFolderName(pair.a.service->SelfName(), pair.a.service->Fingerprint());
        EXPECT_TRUE(g_file_test((pair.b.home / ("share/Received/" + sender + "/one.txt")).c_str(), G_FILE_TEST_IS_REGULAR));
        EXPECT_TRUE(g_file_test((pair.b.home / ("share/Received/" + sender + "/trip/day1/p.txt")).c_str(), G_FILE_TEST_IS_REGULAR));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.receivedFrom.empty(); }, WaitMs));
        EXPECT_NE(pair.b.receivedFrom[0].find(":2"), std::string::npos);

        // What was received is not served back to others.
        bool listedAgain = false;
        RemoteListing again;
        pair.a.service->List(pair.b.service->Fingerprint(), "", [&](RemoteListing result) {
            again = std::move(result);
            listedAgain = true;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return listedAgain; }, WaitMs));
        for (const RemoteItem& item : again.items)
        {
            EXPECT_NE(item.name, ReceivedFolder);
        }
    }

    TEST(Service, DropsToOneComputerLineUpAndEndWithOneSummary)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        constexpr size_t BigBytes = 48 * 1024 * 1024;
        pair.a.home.MakeFile("big.bin", std::string(BigBytes, 'x'));
        pair.a.home.MakeFile("small1.txt", "1");
        pair.a.home.MakeFile("small2.txt", "2");

        std::vector<std::string> order;
        std::vector<SendProgress> finished;
        auto record = [&](const std::string& name) {
            return [&, name](const SendProgress& progress) {
                if (progress.finished)
                {
                    order.push_back(name);
                    finished.push_back(progress);
                }
            };
        };
        const std::string target = pair.b.service->Fingerprint();
        pair.a.service->Send(target, {pair.a.home / "big.bin"}, record("big"));
        pair.a.service->Send(target, {pair.a.home / "small1.txt"}, record("small1"));
        pair.a.service->Send(target, {pair.a.home / "small2.txt"}, record("small2"));

        // While the big one moves, the door says two drops wait and counts every file.
        bool sawQueue = false;
        ASSERT_TRUE(TestSupport::RunUntil(
            [&] {
                const PeerView* other = pair.a.Other();
                sawQueue = sawQueue || (other && other->queued > 0 && other->filesTotal >= 2);
                return finished.size() == 3;
            },
            WaitMs * 4));
        EXPECT_TRUE(sawQueue);
        EXPECT_EQ(order, (std::vector<std::string>{"big", "small1", "small2"}));
        for (const SendProgress& progress : finished)
        {
            EXPECT_TRUE(progress.ok) << progress.error;
        }
        EXPECT_FALSE(finished[0].queueDone);
        EXPECT_FALSE(finished[1].queueDone);
        EXPECT_TRUE(finished[2].queueDone);
        EXPECT_EQ(finished[2].queueFiles, 3);
        EXPECT_EQ(finished[2].queueFailures, 0);
        const std::string sender = ShareFs::SafeFolderName(pair.a.service->SelfName(), pair.a.service->Fingerprint());
        EXPECT_TRUE(g_file_test((pair.b.home / ("share/Received/" + sender + "/small2.txt")).c_str(), G_FILE_TEST_IS_REGULAR));
        // The door goes quiet once the line is empty.
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->progress < 0 && pair.a.Other()->queued == 0; }, WaitMs));
    }

    TEST(Service, ADropWithNothingToSendDoesNotDisturbTheLine)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.a.home.MakeFile("ok.txt", "fine");
        pair.a.home.MakeFile(".dot", "skipped");
        std::vector<SendProgress> finished;
        const std::string target = pair.b.service->Fingerprint();
        pair.a.service->Send(target, {pair.a.home / "ok.txt"}, [&](const SendProgress& p) { finished.push_back(p); });
        pair.a.service->Send(target, {pair.a.home / ".dot"}, [&](const SendProgress& p) { finished.push_back(p); });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished.size() == 2; }, WaitMs));
        const auto good = std::find_if(finished.begin(), finished.end(), [](const SendProgress& p) { return p.ok; });
        const auto bad = std::find_if(finished.begin(), finished.end(), [](const SendProgress& p) { return !p.ok; });
        ASSERT_NE(good, finished.end());
        ASSERT_NE(bad, finished.end());
        EXPECT_NE(bad->error.find("Nothing to send"), std::string::npos);
    }

    TEST(Service, WhenTheOtherComputerSaysGoodbyeTheLineStopsAndEmpties)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        constexpr size_t BigBytes = 96 * 1024 * 1024;
        pair.a.home.MakeFile("big.bin", std::string(BigBytes, 'y'));
        pair.a.home.MakeFile("next.txt", "n");
        std::vector<SendProgress> finished;
        const std::string target = pair.b.service->Fingerprint();
        pair.a.service->Send(target, {pair.a.home / "big.bin"}, [&](const SendProgress& p) { finished.push_back(p); });
        pair.a.service->Send(target, {pair.a.home / "next.txt"}, [&](const SendProgress& p) { finished.push_back(p); });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->progress >= 0; }, WaitMs));
        pair.b.service->SayGoodbye(false);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished.size() == 2; }, WaitMs * 2));
        EXPECT_TRUE(finished.back().queueDone);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.a.Other() || pair.a.Other()->progress < 0; }, WaitMs));
    }

    TEST(Service, StatsFlowOnlyToWatchers)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        PeerStats stats;
        stats.cpuPercent = 35;
        stats.cores = 8;
        stats.memUsed = 4e9;
        stats.memTotal = 16e9;
        stats.disks.push_back({"/", 50e9, 100e9});
        // Nobody watches yet: nothing is known about b.
        pair.b.service->SetLocalStats(stats);
        TestSupport::RunUntil([] { return false; }, 500);
        EXPECT_FALSE(pair.a.Other()->stats.known);

        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other()->stats.known; }, WaitMs));
        EXPECT_EQ(pair.a.Other()->stats.cpuPercent, 35);
        EXPECT_EQ(pair.a.Other()->stats.disks.size(), 1u);
        EXPECT_TRUE(pair.b.service->BeingWatched());

        stats.cpuPercent = 60;
        pair.b.service->SetLocalStats(stats);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other()->stats.cpuPercent == 60; }, WaitMs));

        pair.a.service->SetWatching(false);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.service->BeingWatched(); }, WaitMs));
    }

    TEST(Service, AGoodbyeShowsTheDoorAsTurnedOff)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SayGoodbye(false);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return Sees(pair.a, PeerState::Off); }, WaitMs));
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
        ASSERT_TRUE(TestSupport::RunUntil([&] { return Sees(pair.a, PeerState::Asleep); }, WaitMs));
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
                ShareCallbacks callbacks;
                callbacks.peersChanged = [peers](std::vector<PeerView> views) { *peers = std::move(views); };
                callbacks.askPairing = [](const PairPrompt&, std::function<void(bool)> answer) { answer(true); };
                return std::make_unique<ShareService>(settings, callbacks);
            };
            std::vector<PeerView> bPeers;
            auto b = make(&bPeers);
            ASSERT_TRUE(a.service->Start());
            ASSERT_TRUE(b->Start());
            fingerprintB = b->Fingerprint();
            ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() != nullptr; }, WaitMs));
            bool finished = false;
            a.service->Pair(fingerprintB, [&](const PairProgress& progress) { finished = progress.finished; });
            ASSERT_TRUE(TestSupport::RunUntil([&] { return finished && Sees(a, PeerState::Online); }, WaitMs));
            b.reset();
            ASSERT_TRUE(TestSupport::RunUntil([&] { return Sees(a, PeerState::Off); }, WaitMs));

            // It comes back with the same identity and is online again, with no new pairing.
            auto again = make(&bPeers);
            ASSERT_TRUE(again->Start());
            EXPECT_EQ(again->Fingerprint(), fingerprintB);
            ASSERT_TRUE(TestSupport::RunUntil([&] { return Sees(a, PeerState::Online); }, WaitMs));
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
                    std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", to.service->Port(), identity, to.service->Fingerprint(), error));
                    ok = channel && channel->WriteFrame(request) && channel->ReadFrame(reply);
                }
                finished = true;
            });
            const bool done = TestSupport::RunUntil([&] { return finished.load(); }, WaitMs);
            worker.join();
            return done && ok;
        }
    }

    TEST(Service, ACustomBulkHandlerAnswersPairedComputersOnly)
    {
        Machine a, b;
        b.service->Protocol().bulk.Add(std::make_unique<EchoHandler>());
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));

        Fields reply;
        ASSERT_TRUE(Ask(a, b, {"ECHO", "hi"}, reply));
        ASSERT_FALSE(reply.empty());
        EXPECT_EQ(reply[0], "ERR");

        bool finished = false, accepted = false;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        ASSERT_TRUE(accepted);

        reply.clear();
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
        EXPECT_NE(protocol.bulk.Find({"CMDS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENCAPS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GEN", "", "7b7d", "0"}), nullptr);
        for (const char* verb : {"SUBSCRIBE", "UNSUBSCRIBE", "STATS", "GENJOB", "WORKERS", "GENERATION", "GOODBYE"})
        {
            EXPECT_NE(protocol.control.Find(verb), nullptr) << verb;
        }
    }

    namespace
    {
        // Everything a command wrote and how it ended, read off the main thread.
        struct Transcript
        {
            std::string output;
            bool exited{};
            int code{-1};
            std::atomic<bool> finished{false};
            std::thread reader;
            std::shared_ptr<ExecStream> stream;
            std::string error;
            bool opened{};

            ~Transcript()
            {
                if (stream)
                {
                    stream->Close();
                }
                if (reader.joinable())
                {
                    reader.join();
                }
            }

            void Start(Machine& from, Machine& to, const ExecRequest& request)
            {
                from.service->OpenExec(to.service->Fingerprint(), request, [this](std::shared_ptr<ExecStream> opened_stream, const std::string& why) {
                    stream = std::move(opened_stream);
                    error = why;
                    opened = true;
                    if (!stream)
                    {
                        finished = true;
                        return;
                    }
                    reader = std::thread([this] {
                        ExecOutput out;
                        while (stream->Read(out))
                        {
                            if (out.kind == ExecOutput::Kind::Exit)
                            {
                                exited = true;
                                code = out.exitCode;
                                break;
                            }
                            output += out.data;
                        }
                        finished = true;
                    });
                });
            }
        };
    }

    TEST(Service, APairedComputerRunsACommandHereAndGetsItsOutputAndExitCode)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "greet";
        request.command = "echo hello-from-b; exit 3";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.finished.load(); }, WaitMs));
        EXPECT_TRUE(transcript.exited);
        EXPECT_EQ(transcript.code, 3);
        EXPECT_NE(transcript.output.find("hello-from-b"), std::string::npos);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.remoteRuns.empty(); }, WaitMs));
        EXPECT_NE(pair.b.remoteRuns[0].find(":greet"), std::string::npos);
    }

    TEST(Service, WhatIsTypedReachesTheCommandAndTheWindowSizeFollows)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "cat";
        request.command = "read line; echo got:$line; stty size";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.opened; }, WaitMs));
        ASSERT_TRUE(transcript.stream);
        ExecInput size;
        size.kind = ExecInput::Kind::Size;
        size.size = {100, 30};
        ASSERT_TRUE(transcript.stream->Write(size));
        ExecInput typed;
        typed.kind = ExecInput::Kind::Data;
        typed.data = "ping\n";
        ASSERT_TRUE(transcript.stream->Write(typed));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.finished.load(); }, WaitMs));
        EXPECT_NE(transcript.output.find("got:ping"), std::string::npos);
        EXPECT_NE(transcript.output.find("30 100"), std::string::npos) << transcript.output;
        EXPECT_EQ(transcript.code, 0);
    }

    TEST(Service, HangingUpEndsTheCommandThere)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        TestSupport::TempDir& home = pair.b.home;
        const std::string marker = home / "alive";
        Transcript transcript;
        ExecRequest request;
        request.name = "loop";
        request.command = "while true; do touch '" + marker + "'; sleep 0.1; done";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return g_file_test(marker.c_str(), G_FILE_TEST_EXISTS); }, WaitMs));
        transcript.stream->Close();
        TestSupport::RunUntil([] { return false; }, 3000);
        unlink(marker.c_str());
        TestSupport::RunUntil([] { return false; }, 1000);
        EXPECT_FALSE(g_file_test(marker.c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(Service, UnpairedComputersAndComputersWithTheSwitchOffCannotRunCommands)
    {
        Machine a, b(false);
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        Transcript unpaired;
        ExecRequest request;
        request.command = "echo no";
        unpaired.Start(a, b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return unpaired.opened; }, WaitMs));
        EXPECT_FALSE(unpaired.stream);

        bool finished = false, accepted = false;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        ASSERT_TRUE(accepted);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return Sees(a, PeerState::Online); }, WaitMs));
        Transcript off;
        off.Start(a, b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return off.opened; }, WaitMs));
        EXPECT_FALSE(off.stream);
        EXPECT_NE(off.error.find("off"), std::string::npos);
        EXPECT_TRUE(b.remoteRuns.empty());
    }

    TEST(Service, SharedCommandsShowUpOnThePairedComputerAndFollowChanges)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SetSharedCommands({{"7", "Build", "make -j8", "~/src"}});
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->commands.size() == 1; }, WaitMs));
        const PeerCommand& shown = pair.a.Other()->commands[0];
        EXPECT_EQ(shown.id, "7");
        EXPECT_EQ(shown.name, "Build");
        EXPECT_EQ(shown.command, "make -j8");
        EXPECT_EQ(shown.cwd, "~/src");

        pair.b.service->SetSharedCommands({});
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->commands.empty(); }, WaitMs));
    }

    TEST(Service, SharedCommandsAreNotShownToStrangers)
    {
        Machine a, b;
        b.service->SetSharedCommands({{"1", "Secret", "echo", ""}});
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        TestSupport::RunUntil([] { return false; }, 500);
        EXPECT_TRUE(a.Other()->commands.empty());
    }

    namespace
    {
        constexpr const char* UpdateContents = "pretend this is a source archive";

        // Sends `contents` as an update from a to b and waits for the answer.
        bool SendUpdateFromA(PairedPair& pair, const std::string& contents, std::string& error)
        {
            pair.a.home.MakeFile("update.tar.gz", contents);
            bool finished = false, ok = false;
            pair.a.service->SendUpdate(pair.b.service->Fingerprint(), pair.a.home / "update.tar.gz", [&](bool sent, const std::string& why) {
                finished = true;
                ok = sent;
                error = why;
            });
            return TestSupport::RunUntil([&] { return finished; }, WaitMs) && ok;
        }
    }

    TEST(Service, APairedComputerCanSendAnUpdateThatWaitsForApproval)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        std::string error;
        ASSERT_TRUE(SendUpdateFromA(pair, UpdateContents, error)) << error;
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.updates.empty(); }, WaitMs));
        const std::string archive = pair.b.home / "update/incoming.tar.gz";
        EXPECT_EQ(pair.b.updates[0], pair.b.Other()->name + ":" + archive + ":ask");
        g_autofree char* contents = nullptr;
        ASSERT_TRUE(g_file_get_contents(archive.c_str(), &contents, nullptr, nullptr));
        EXPECT_STREQ(contents, UpdateContents);
    }

    TEST(Service, AnUpdateIsNotAskedAboutWhenThePolicyIsAuto)
    {
        PairedPair pair(UpdatePolicy::Auto);
        ASSERT_TRUE(pair.Pair());
        std::string error;
        ASSERT_TRUE(SendUpdateFromA(pair, UpdateContents, error)) << error;
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.updates.empty(); }, WaitMs));
        EXPECT_NE(pair.b.updates[0].find(":auto"), std::string::npos);
    }

    TEST(Service, AComputerThatRefusesUpdatesSaysSoAndKeepsNothing)
    {
        PairedPair pair(UpdatePolicy::Off);
        ASSERT_TRUE(pair.Pair());
        std::string error;
        EXPECT_FALSE(SendUpdateFromA(pair, UpdateContents, error));
        EXPECT_NE(error.find("off"), std::string::npos);
        TestSupport::RunUntil([] { return false; }, 300);
        EXPECT_TRUE(pair.b.updates.empty());
        EXPECT_FALSE(g_file_test((pair.b.home / "update/incoming.tar.gz").c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(Service, AStrangerCannotSendAnUpdate)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        a.home.MakeFile("update.tar.gz", UpdateContents);
        bool finished = false, ok = true;
        a.service->SendUpdate(b.service->Fingerprint(), a.home / "update.tar.gz", [&](bool sent, const std::string&) {
            finished = true;
            ok = sent;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        EXPECT_FALSE(ok);
        EXPECT_TRUE(b.updates.empty());
    }

    namespace
    {
        // A stand-in for `tm worker`: caps prints what it makes; run copies
        // inputs/key.png to out/copy.png, writes out/result.json and says how
        // it goes on stderr. A spec with "fail" exits 3; with "wait" it keeps
        // touching <home>/alive until stopped.
        constexpr const char* FakeWorker = R"(#!/bin/sh
case "$1" in
caps) printf '{"worker":"fake","kinds":["image"]}\n'; exit 0 ;;
workers) printf 'fake\t1\t\timage\nslow\t0\tno model\t\n'; exit 0 ;;
run) ;;
*) exit 2 ;;
esac
job="$2"
printf '%s' "$job" > HOME/last-job
echo "WORKER fake" >&2
echo "PROGRESS 0.5 halfway" >&2
if grep -q '"wait"' "$job/spec.json"; then
  while true; do touch HOME/alive; sleep 0.1; done
fi
cat "$job/inputs/key.png" > "$job/out/copy.png" 2>/dev/null
printf '{"version":1,"files":[{"name":"copy.png","role":"main"}]}' > "$job/out/result.json"
echo "done" >&2
if grep -q '"fail"' "$job/spec.json"; then exit 3; fi
exit 0
)";

        // b runs jobs with the fake worker (unless `on` is false or there is no command).
        std::function<void(ShareSettings&, TestSupport::TempDir&)> Generator(bool on = true, bool withCommand = true, int timeout = 60)
        {
            return [=](ShareSettings& settings, TestSupport::TempDir& home) {
                std::string script = FakeWorker;
                for (size_t at = script.find("HOME"); at != std::string::npos; at = script.find("HOME", at))
                {
                    script.replace(at, 4, home.Path());
                }
                home.MakeFile("worker.sh", script);
                g_chmod((home / "worker.sh").c_str(), 0700);
                settings.generate = on;
                settings.genCommand = withCommand ? home / "worker.sh" : "";
                settings.genTimeoutSeconds = timeout;
            };
        }

        // Runs `work` on a fresh connection from `from` to `to`, off the main thread so its loop keeps running.
        bool OnConnection(Machine& from, Machine& to, const std::function<void(Channel&)>& work, int waitMs = WaitMs)
        {
            std::atomic<bool> finished{false};
            bool connected = false;
            std::thread worker([&] {
                Identity identity;
                if (identity.LoadOrCreate(from.home / "data/identity"))
                {
                    std::string error;
                    std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", to.service->Port(), identity, to.service->Fingerprint(), error));
                    if (channel)
                    {
                        connected = true;
                        work(*channel);
                    }
                }
                finished = true;
            });
            const bool done = TestSupport::RunUntil([&] { return finished.load(); }, waitMs);
            worker.join();
            return done && connected;
        }

        struct JobResult
        {
            GenOutcome outcome;
            std::vector<std::string> log;
        };

        JobResult RunJob(PairedPair& pair, const std::string& spec, std::vector<std::string> inputs = {}, int waitMs = WaitMs)
        {
            JobResult result;
            pair.a.home.MakeFolder("out");
            EXPECT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
                GenJob job(channel);
                result.outcome = job.Run({"fire wall", spec, 0}, inputs, pair.a.home / "out", [&](const std::string& line) { result.log.push_back(line); });
            }, waitMs));
            return result;
        }

        std::string Contents(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            gsize length = 0;
            return g_file_get_contents(path.c_str(), &contents, &length, nullptr) ? std::string(contents, length) : std::string("<missing>");
        }

        // Whether the worker still runs: it touches the marker every 0.1 s.
        bool StillTouching(const std::string& marker)
        {
            unlink(marker.c_str());
            TestSupport::RunUntil([] { return false; }, 1000);
            return g_file_test(marker.c_str(), G_FILE_TEST_EXISTS);
        }
    }

    TEST(Service, AJobRunsOnThePairedComputerAndItsFilesComeBack)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        pair.a.home.MakeFile("key.png", std::string("PNG\0data\n", 9));
        const JobResult result = RunJob(pair, "{\"id\":\"fire-wall-clip\"}", {pair.a.home / "key.png"});
        ASSERT_TRUE(result.outcome.done) << result.outcome.error;
        EXPECT_EQ(result.outcome.exitCode, 0);
        EXPECT_EQ(result.outcome.files, (std::vector<std::string>{"copy.png", "result.json"}));
        EXPECT_EQ(Contents(pair.a.home / "out/copy.png"), std::string("PNG\0data\n", 9));
        EXPECT_NE(Contents(pair.a.home / "out/result.json").find("\"main\""), std::string::npos);
        EXPECT_EQ(result.log, (std::vector<std::string>{"PROGRESS 0.5 halfway", "done"}));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.generating.empty(); }, WaitMs));
        EXPECT_EQ(pair.b.generating[0], pair.b.Other()->name + ":fire wall");

        // The job folder is gone, and it was where the contract says.
        const std::string job = Contents(pair.b.home / "last-job");
        EXPECT_EQ(job.rfind(pair.b.home / "gen/", 0), 0u) << job;
        EXPECT_FALSE(g_file_test(job.c_str(), G_FILE_TEST_EXISTS));

        // What the worker can make, as it said.
        Fields reply;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENCAPS"}) && channel.ReadFrame(reply); }));
        EXPECT_EQ(ParseGenCapsReply(reply), std::string("{\"worker\":\"fake\",\"kinds\":[\"image\"]}"));
    }

    TEST(Service, AFailedJobStillSendsWhatItWroteThenItsExitCode)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        const JobResult result = RunJob(pair, "{\"fail\":true}");
        ASSERT_TRUE(result.outcome.done) << result.outcome.error;
        EXPECT_EQ(result.outcome.exitCode, 3);
        // No input came, so only result.json (and an empty copy) were written.
        EXPECT_EQ(result.outcome.files, (std::vector<std::string>{"copy.png", "result.json"}));
        EXPECT_TRUE(g_file_test((pair.a.home / "out/result.json").c_str(), G_FILE_TEST_IS_REGULAR));
    }

    TEST(Service, JobsAreRefusedWhileGeneratingIsOffOrNoWorkerIsSetUp)
    {
        for (const bool on : {false, true})
        {
            PairedPair pair(Generator(on, !on));
            ASSERT_TRUE(pair.Pair());
            const std::string expected = on ? "No generator is set up on that computer." : "Generating is off on that computer.";
            const JobResult result = RunJob(pair, "{}");
            EXPECT_FALSE(result.outcome.done);
            EXPECT_EQ(result.outcome.error, expected);
            Fields reply;
            ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENCAPS"}) && channel.ReadFrame(reply); }));
            EXPECT_EQ(reply, (Fields{"ERR", expected}));
            EXPECT_TRUE(pair.b.generating.empty());
        }
    }

    TEST(Service, CancellingStopsTheWorkerAndOneJobRunsAtATime)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        const std::string marker = pair.b.home / "alive";
        GenOutcome outcome;
        Fields second;
        pair.a.home.MakeFolder("out");
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenJob job(channel);
            std::thread canceller([&] {
                for (int waited = 0; waited < WaitMs && !g_file_test(marker.c_str(), G_FILE_TEST_EXISTS); waited += 50)
                {
                    g_usleep(50 * 1000);
                }
                // A second job while this one runs is turned away.
                Identity identity;
                identity.LoadOrCreate(pair.a.home / "data/identity");
                std::string error;
                std::unique_ptr<Channel> other(Channel::Connect("127.0.0.1", pair.b.service->Port(), identity, pair.b.service->Fingerprint(), error));
                if (other)
                {
                    other->WriteFrame(EncodeGenRequest({"second", "{}", 0}));
                    other->ReadFrame(second);
                }
                job.Cancel();
            });
            outcome = job.Run({"waits", "{\"wait\":true}", 0}, {}, pair.a.home / "out", nullptr);
            canceller.join();
        }));
        EXPECT_FALSE(outcome.done);
        EXPECT_EQ(outcome.error, "Cancelled.");
        EXPECT_EQ(second, (Fields{"ERR", "Busy with another job."}));
        EXPECT_FALSE(StillTouching(marker));
        EXPECT_FALSE(g_file_test(Contents(pair.b.home / "last-job").c_str(), G_FILE_TEST_EXISTS));

        // The slot is free again.
        const JobResult next = RunJob(pair, "{}");
        EXPECT_TRUE(next.outcome.done) << next.outcome.error;
    }

    TEST(Service, AJobsProgressReachesStatusTheDesktopAndWatchers)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        // a's window shows b: b's job goes to it as GENJOB frames.
        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.service->BeingWatched(); }, WaitMs));
        Fields idle, during;
        pair.a.home.MakeFolder("out");
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            Identity identity;
            identity.LoadOrCreate(pair.a.home / "data/identity");
            auto ask = [&](Fields& reply) {
                std::string error;
                std::unique_ptr<Channel> other(Channel::Connect("127.0.0.1", pair.b.service->Port(), identity, pair.b.service->Fingerprint(), error));
                if (other)
                {
                    other->WriteFrame({"GENSTATUS"});
                    other->ReadFrame(reply);
                }
            };
            ask(idle);
            GenJob job(channel);
            std::thread watcher([&] {
                // The PROGRESS line has reached a's view of b (so GENSTATUS has it too).
                for (int waited = 0; waited < WaitMs && !pair.a.sawGenProgress; waited += 50)
                {
                    g_usleep(50 * 1000);
                }
                ask(during);
                job.Cancel();
            });
            job.Run({"waits", "{\"wait\":true}", 0}, {}, pair.a.home / "out", nullptr);
            watcher.join();
        }, WaitMs * 3));

        const auto before = ParseGenStatusReply(idle);
        ASSERT_TRUE(before);
        EXPECT_EQ(before->json, "{\"running\":false}");
        EXPECT_EQ(before->text, "Idle");
        const auto status = ParseGenStatusReply(during);
        ASSERT_TRUE(status) << (during.empty() ? "" : during[0]);
        EXPECT_NE(status->json.find("\"running\":true,\"label\":\"waits\""), std::string::npos) << status->json;
        EXPECT_NE(status->json.find("\"progress\":0.5,\"message\":\"halfway\""), std::string::npos) << status->json;
        EXPECT_EQ(status->text.rfind("waits for ", 0), 0u) << status->text;
        EXPECT_NE(status->text.find("50% · halfway"), std::string::npos) << status->text;

        // b's desktop heard the progress and the end; a's view of b shows it, then not.
        ASSERT_EQ(pair.b.genProgress.size(), 1u);
        EXPECT_NE(pair.b.genProgress[0].find(":waits:50:halfway"), std::string::npos) << pair.b.genProgress[0];
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.genEnded.empty(); }, WaitMs));
        EXPECT_NE(pair.b.genEnded[0].find(":waits:Cancelled."), std::string::npos) << pair.b.genEnded[0];
        ASSERT_FALSE(pair.a.genSeen.empty());
        EXPECT_EQ(pair.a.genSeen.back().label, "waits");
        EXPECT_FLOAT_EQ(pair.a.genSeen.back().progress, 0.5f);
        EXPECT_EQ(pair.a.genSeen.back().message, "halfway");
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && !pair.a.Other()->gen.running; }, WaitMs));

        // And afterwards, the last job.
        Fields after;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            channel.WriteFrame({"GENSTATUS"});
            channel.ReadFrame(after);
        }));
        const auto last = ParseGenStatusReply(after);
        ASSERT_TRUE(last);
        EXPECT_NE(last->json.find("\"last\":{\"label\":\"waits\",\"outcome\":\"Cancelled.\""), std::string::npos) << last->json;
    }

    TEST(Service, WorkersReachWatchersAndTheJobSaysWhichOneHasIt)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        // b asked its gen-command for its workers when it started; its own door has them.
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.peers.empty() && pair.b.peers[0].workers.size() == 2; }, WaitMs));
        EXPECT_EQ(pair.b.peers[0].workers[1], (PeerWorker{"slow", false, "no model", ""}));
        // a's window shows b: the workers come with the subscription.
        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->workers.size() == 2; }, WaitMs));
        EXPECT_EQ(pair.a.Other()->workers[0], (PeerWorker{"fake", true, "", "image"}));

        // A job: the worker named itself, to b's own view and a's view of b, and its WORKER line is no log line.
        std::vector<std::string> log;
        GenOutcome outcome;
        pair.a.home.MakeFolder("out");
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenJob job(channel);
            std::thread stopper([&] {
                for (int waited = 0; waited < WaitMs && !pair.a.sawGenProgress; waited += 50)
                {
                    g_usleep(50 * 1000);
                }
                // b's user stops it from the figure's menu.
                pair.b.service->StopLocalJob();
            });
            outcome = job.Run({"waits", "{\"wait\":true}", 0}, {}, pair.a.home / "out", [&](const std::string& line) { log.push_back(line); });
            stopper.join();
        }, WaitMs * 3));
        EXPECT_FALSE(outcome.done);
        EXPECT_EQ(outcome.error, "Stopped by that computer's user.");
        EXPECT_EQ(std::count(log.begin(), log.end(), "WORKER fake"), 0) << log.size();
        ASSERT_FALSE(pair.a.genSeen.empty());
        EXPECT_EQ(pair.a.genSeen.back().worker, "fake");
        const auto named = std::find_if(pair.b.ownJobSeen.begin(), pair.b.ownJobSeen.end(), [](const PeerGenJob& job) { return job.worker == "fake"; });
        EXPECT_NE(named, pair.b.ownJobSeen.end());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.genEnded.empty(); }, WaitMs));
        EXPECT_NE(pair.b.genEnded[0].find(":waits:Stopped by that computer's user."), std::string::npos) << pair.b.genEnded[0];
        // Nothing left to stop.
        EXPECT_FALSE(pair.b.service->StopLocalJob());
    }

    TEST(Service, StatusIsRefusedWhereJobsAreOff)
    {
        PairedPair pair(Generator(false));
        ASSERT_TRUE(pair.Pair());
        Fields reply;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            channel.WriteFrame({"GENSTATUS"});
            channel.ReadFrame(reply);
        }));
        EXPECT_EQ(reply, (Fields{"ERR", "Generating is off on that computer."}));
    }

    TEST(Service, DroppingTheConnectionStopsTheWorker)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        const std::string marker = pair.b.home / "alive";
        GenOutcome outcome;
        pair.a.home.MakeFolder("out");
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenJob job(channel);
            std::thread dropper([&] {
                for (int waited = 0; waited < WaitMs && !g_file_test(marker.c_str(), G_FILE_TEST_EXISTS); waited += 50)
                {
                    g_usleep(50 * 1000);
                }
                channel.Close();
            });
            outcome = job.Run({"dropped", "{\"wait\":true}", 0}, {}, pair.a.home / "out", nullptr);
            dropper.join();
        }));
        EXPECT_FALSE(outcome.done);
        TestSupport::RunUntil([] { return false; }, 3000);
        EXPECT_FALSE(StillTouching(marker));
        EXPECT_FALSE(g_file_test(Contents(pair.b.home / "last-job").c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(Service, AJobPastItsTimeoutIsStopped)
    {
        PairedPair pair(Generator(true, true, 1));
        ASSERT_TRUE(pair.Pair());
        const JobResult result = RunJob(pair, "{\"wait\":true}");
        EXPECT_FALSE(result.outcome.done);
        EXPECT_NE(result.outcome.error.find("gen-timeout"), std::string::npos) << result.outcome.error;
        EXPECT_FALSE(StillTouching(pair.b.home / "alive"));
    }

    TEST(Service, InputsWithBadNamesAreRefusedOnBothEnds)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        pair.a.home.MakeFile(".hidden", "x");
        const JobResult local = RunJob(pair, "{}", {pair.a.home / ".hidden"});
        EXPECT_FALSE(local.outcome.done);
        EXPECT_NE(local.outcome.error.find("plain file names"), std::string::npos);

        // A computer that sends one anyway gets FAIL, and nothing escapes the job folder.
        Fields accepted, answer;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            if (channel.WriteFrame(EncodeGenRequest({"evil", "{}", 1})) && channel.ReadFrame(accepted))
            {
                channel.WriteFrame({"FILE", HexEncode("../escaped"), "1"});
                channel.WriteAll("x", 1);
                channel.ReadFrame(answer);
            }
        }));
        EXPECT_EQ(accepted, (Fields{"OK"}));
        ASSERT_EQ(answer.size(), 2u);
        EXPECT_EQ(answer[0], "FAIL");
        EXPECT_FALSE(g_file_test((pair.b.home / "gen/escaped").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(pair.b.generating.empty());
    }

    TEST(Service, PairedComputersAreListedOnTheLocalSocket)
    {
        PairedPair pair({}, [](ShareSettings& settings, TestSupport::TempDir& home) { settings.apiSocket = home / "run/api.sock"; });
        ASSERT_TRUE(pair.Pair());
        const std::string path = pair.a.home / "run/api.sock";
        std::vector<ApiPeer> peers;
        std::string error;
        std::atomic<bool> asked{false};
        std::thread client([&] {
            AskPeers(path, peers, error);
            asked = true;
        });
        TestSupport::RunUntil([&] { return asked.load(); }, WaitMs);
        client.join();
        ASSERT_EQ(peers.size(), 1u) << error;
        EXPECT_EQ(peers[0].fingerprint, pair.b.service->Fingerprint());
        EXPECT_TRUE(peers[0].online);
        EXPECT_FALSE(peers[0].address.empty());
        EXPECT_EQ(peers[0].port, pair.b.service->Port());
        pair.b.service.reset();
        pair.a.service.reset();
        EXPECT_FALSE(g_file_test(path.c_str(), G_FILE_TEST_EXISTS));
    }
}
