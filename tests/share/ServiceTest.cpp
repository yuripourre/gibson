#include "ShareService.h"

#include "Listener.h"
#include "RemoteExec.h"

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

        // This run's discovery port: a free one, the same for every machine in
        // it, so runs side by side (ctest -j) and a running Gibson stay apart.
        uint16_t BeaconPortForThisRun()
        {
            static const uint16_t port = [] {
                g_autoptr(GSocket) probe = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_DEFAULT, nullptr);
                g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
                g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, 0);
                if (probe == nullptr || !g_socket_bind(probe, address, FALSE, nullptr))
                {
                    return BeaconPort;
                }
                g_autoptr(GSocketAddress) bound = g_socket_get_local_address(probe, nullptr);
                return bound ? g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(bound)) : BeaconPort;
            }();
            return port;
        }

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
            // The key each of those jobs had while it ran.
            std::vector<std::string> generatingJobs;
            std::vector<std::string> genProgress;
            std::vector<std::string> genEnded;
            // The other computer's job, each time its view changed while one ran.
            std::vector<PeerGenJob> genSeen;
            // This computer's own job, each time its view changed while one ran.
            std::vector<PeerGenJob> ownJobSeen;
            std::atomic<bool> sawGenProgress{false};
            // Each prism set here by another computer: sender, key, how many bytes.
            std::vector<std::string> prismSets;
            ShareSettings settings;
            ShareCallbacks callbacks;
            std::unique_ptr<ShareService> service;

            explicit Machine(bool remoteCommands = true, UpdatePolicy updatePolicy = UpdatePolicy::Ask,
                const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweak = {})
            {
                home.MakeFolder("share");
                settings.dataFolder = home / "data";
                settings.peersFile = home / "peers.ini";
                settings.shareFolder = home / "share";
                settings.cacheFolder = home / "cache";
                settings.testMode = true;
                settings.beaconPort = BeaconPortForThisRun();
                settings.listenPort = 0;
                settings.remoteCommands = remoteCommands;
                settings.commandScopes = false;
                settings.updatePolicy = updatePolicy;
                settings.updateFolder = home / "update";
                settings.genFolder = home / "gen";
                settings.genJobsFolder = home / "jobs";
                if (tweak)
                {
                    tweak(settings, home);
                }
                callbacks.generating = [this](const std::string& job, const std::string& sender, const std::string& label) {
                    generating.push_back(sender + ":" + label);
                    generatingJobs.push_back(job);
                };
                callbacks.updateReceived = [this](const std::string& sender, const std::string& archive, bool needsApproval) {
                    updates.push_back(sender + ":" + archive + ":" + (needsApproval ? "ask" : "auto"));
                };
                callbacks.remoteRun = [this](const std::string& sender, const std::string& name) { remoteRuns.push_back(sender + ":" + name); };
                callbacks.genProgress = [this](const std::string&, const std::string& sender, const std::string& label, float progress, const std::string& message) {
                    genProgress.push_back(sender + ":" + label + ":" + std::to_string(static_cast<int>(progress * 100)) + ":" + message);
                };
                callbacks.genEnded = [this](const std::string&, const std::string& sender, const std::string& label, const std::string& outcome) {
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
                callbacks.prismSet = [this](const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh) {
                    prismSets.push_back(sender + ":" + key + ":" + std::to_string(mesh.size()));
                };
                service = std::make_unique<ShareService>(settings, callbacks);
            }

            // Gibson quits and starts again (an update, a crash) over the same folders.
            bool Restart()
            {
                service.reset();
                peers.clear();
                service = std::make_unique<ShareService>(settings, callbacks);
                return service->Start();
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
            // The code a's screen showed while asking.
            std::string code;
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
                    if (progress.confirm)
                    {
                        progress.confirm(true);
                    }
                    finished = progress.finished;
                    accepted = progress.accepted;
                    if (!progress.code.empty())
                    {
                        code = progress.code;
                    }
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
        EXPECT_EQ(pair.b.prompts[0].code.size(), 6u);
        EXPECT_EQ(pair.b.prompts[0].code, pair.code);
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
            if (progress.confirm)
            {
                progress.confirm(true);
            }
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

    TEST(Service, PortNamesReachWatchers)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        // Set before anyone watches: it comes with the subscription.
        pair.b.service->SetLocalPortNames({{48577, "hermes", "hermes"}});
        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->portNames.size() == 1; }, WaitMs));
        EXPECT_EQ(pair.a.Other()->portNames[0], (PeerPortName{48577, "hermes", "hermes"}));
        // And when it changes.
        pair.b.service->SetLocalPortNames({{41389, "", "claude"}, {48577, "hermes", "hermes"}});
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other()->portNames.size() == 2; }, WaitMs));
        EXPECT_EQ(pair.a.Other()->portNames[0].process, "claude");
    }

    TEST(Service, TheWebPortReachesWatchersAndGoesWhenTurnedOff)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SetLocalWebPort(47616);
        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->webPort == 47616; }, WaitMs));
        // Turned off, it says so, and the other computer forgets it.
        pair.b.service->SetLocalWebPort(0);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other()->webPort == 0; }, WaitMs));
    }

    TEST(Service, TheCpuTemperatureReachesWatchersAndComesWithTheSubscription)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        // Told before anyone watches: it comes when they start.
        pair.b.service->SetLocalCpuTemp(70);
        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->celsius == 70; }, WaitMs));
        pair.b.service->SetLocalCpuTemp(55);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other()->celsius == 55; }, WaitMs));
    }

    TEST(Service, ThePrismModelReachesWatchersAndItsMeshIsServedAlone)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        const std::vector<uint8_t> mesh{'G', 'B', 'M', '1', 7, 7, 7};
        const std::string key = Sha256Hex(std::string_view(reinterpret_cast<const char*>(mesh.data()), mesh.size()));
        const std::string other(64, 'e');
        pair.b.service->SetPrismMeshReader([&](const std::string& asked) { return asked == key || asked == other ? mesh : std::vector<uint8_t>{}; });
        // Set before anyone watches: it comes with the subscription.
        pair.b.service->SetLocalPrismModel(key);
        pair.a.service->SetWatching(true);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->prismModel == key; }, WaitMs));

        bool done = false;
        bool ok = false;
        std::vector<uint8_t> got;
        pair.a.service->FetchPrismMesh(pair.b.service->Fingerprint(), key, [&](bool success, std::vector<uint8_t> bytes, const std::string&) {
            ok = success;
            got = std::move(bytes);
            done = true;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return done; }, WaitMs));
        EXPECT_TRUE(ok);
        EXPECT_EQ(got, mesh);

        // Only the one shown: any other key is refused, even one the reader would give.
        done = false;
        std::string error;
        pair.a.service->FetchPrismMesh(pair.b.service->Fingerprint(), other, [&](bool success, std::vector<uint8_t>, const std::string& why) {
            ok = success;
            error = why;
            done = true;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return done; }, WaitMs));
        EXPECT_FALSE(ok);
        EXPECT_NE(error.find("not on its prism"), std::string::npos);

        // Back to plain: watchers forget it.
        pair.b.service->SetLocalPrismModel("");
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other()->prismModel.empty(); }, WaitMs));
    }

    TEST(Service, APrismIsSetOnlyWhereRemoteCommandsAreOn)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        const std::vector<uint8_t> mesh{'G', 'B', 'M', '1', 1, 2, 3};
        const std::string key = Sha256Hex(std::string_view(reinterpret_cast<const char*>(mesh.data()), mesh.size()));
        const auto set = [&](const std::string& withKey, std::vector<uint8_t> bytes) {
            bool done = false;
            std::pair<bool, std::string> result;
            pair.a.service->SetPeerPrism(pair.b.service->Fingerprint(), withKey, std::move(bytes), [&](bool ok, const std::string& error) {
                result = {ok, error};
                done = true;
            });
            EXPECT_TRUE(TestSupport::RunUntil([&] { return done; }, WaitMs));
            return result;
        };

        pair.b.service->SetRemoteCommands(false);
        const auto refused = set(key, mesh);
        EXPECT_FALSE(refused.first);
        EXPECT_NE(refused.second.find("Remote commands are off"), std::string::npos);
        EXPECT_TRUE(pair.b.prismSets.empty());

        pair.b.service->SetRemoteCommands(true);
        EXPECT_TRUE(set(key, mesh).first);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.prismSets.size() == 1; }, WaitMs));
        EXPECT_NE(pair.b.prismSets[0].find(":" + key + ":7"), std::string::npos);

        // Bytes that are not what the key names are refused there.
        std::vector<uint8_t> bent = mesh;
        bent.back() = 9;
        const auto broken = set(key, bent);
        EXPECT_FALSE(broken.first);
        EXPECT_NE(broken.second.find("did not arrive whole"), std::string::npos);

        // And back to plain.
        EXPECT_TRUE(set("", {}).first);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.prismSets.size() == 2; }, WaitMs));
        EXPECT_NE(pair.b.prismSets[1].find("::0"), std::string::npos);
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

    TEST(Service, TheAskerPairsOnlyWhenItsUserSaysTheCodesMatch)
    {
        // The other side accepts (it saw a code it liked), but this side's user
        // says the codes differ: whoever answered is not trusted here.
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));
        bool finished = false, accepted = true, asked = false;
        std::string error;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            if (progress.confirm)
            {
                asked = true;
                progress.confirm(false);
            }
            finished = progress.finished;
            accepted = progress.accepted;
            error = progress.error;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        EXPECT_TRUE(asked);
        EXPECT_FALSE(accepted);
        EXPECT_FALSE(error.empty());
        EXPECT_FALSE(a.Other()->paired);
    }

    TEST(Service, PairingAgainAfterForgettingAsksBothUsersAgain)
    {
        // The other side still trusts this one, but answers with a code to compare,
        // never a bare OK, and keeps the name it paired under.
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.a.service->Forget(pair.b.service->Fingerprint());
        ASSERT_FALSE(pair.a.Other()->paired);
        bool finished = false, accepted = false;
        std::string code;
        pair.a.service->Pair(pair.b.service->Fingerprint(), [&](const PairProgress& progress) {
            if (progress.confirm)
            {
                progress.confirm(true);
            }
            if (!progress.code.empty())
            {
                code = progress.code;
            }
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        EXPECT_TRUE(accepted);
        ASSERT_EQ(pair.b.prompts.size(), 2u);
        EXPECT_EQ(pair.b.prompts[1].code, code);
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
                settings.listenPort = 0;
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
            a.service->Pair(fingerprintB, [&](const PairProgress& progress) {
                if (progress.confirm)
                {
                    progress.confirm(true);
                }
                finished = progress.finished;
            });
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

    TEST(Service, PairingTheOldWayOrWithAWrongRevealIsRefusedWithoutAPrompt)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs));

        // No commitment: a code an asker could steer.
        Fields reply;
        ASSERT_TRUE(Ask(a, b, {"PAIR", "Mallory"}, reply));
        EXPECT_EQ(reply, (Fields{"ERR", "outdated"}));

        // A reveal that does not fit the commitment.
        std::atomic<bool> finished{false};
        Fields nonce, last;
        std::thread worker([&] {
            Identity identity;
            if (identity.LoadOrCreate(a.home / "data/identity"))
            {
                std::string error;
                std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", b.service->Port(), identity, b.service->Fingerprint(), error));
                if (channel && channel->WriteFrame({"PAIR", "Mallory", PairingCommit(PairingNonce())}) && channel->ReadFrame(nonce))
                {
                    channel->WriteFrame({"REVEAL", PairingNonce()});
                    channel->ReadFrame(last);
                }
            }
            finished = true;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished.load(); }, WaitMs));
        worker.join();
        ASSERT_EQ(nonce.size(), 2u);
        EXPECT_EQ(nonce[0], "NONCE");
        EXPECT_TRUE(ValidPairingHex(nonce[1]));
        EXPECT_EQ(last, (Fields{"ERR", "failed"}));
        EXPECT_TRUE(b.prompts.empty());
        EXPECT_FALSE(b.Other()->paired);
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
            if (progress.confirm)
            {
                progress.confirm(true);
            }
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

    namespace
    {
        // Everything a command wrote and how it ended, read off the main thread.
        struct Transcript
        {
            std::string output;
            std::string errors;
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
                            (out.kind == ExecOutput::Kind::ErrorData ? errors : output) += out.data;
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

    TEST(Service, OnPipesEveryByteReachesTheCommandAndItsErrorComesBackApart)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "bytes";
        request.pipes = true;
        // Every byte value, Ctrl+C and Ctrl+D among them, as hex: a terminal would have eaten them.
        request.command = "od -An -v -tx1 | tr -d ' \\n'; echo oops >&2; exit 4";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.opened; }, WaitMs));
        ASSERT_TRUE(transcript.stream);
        std::string bytes;
        std::string hex;
        for (int b = 0; b < 256; b++)
        {
            bytes.push_back(static_cast<char>(b));
            char two[3];
            std::snprintf(two, sizeof two, "%02x", b);
            hex += two;
        }
        ExecInput data;
        data.kind = ExecInput::Kind::Data;
        data.data = bytes;
        ASSERT_TRUE(transcript.stream->Write(data));
        ExecInput end;
        end.kind = ExecInput::Kind::EndOfInput;
        ASSERT_TRUE(transcript.stream->Write(end));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.finished.load(); }, WaitMs));
        EXPECT_EQ(transcript.output, hex);
        EXPECT_EQ(transcript.errors, "oops\n");
        EXPECT_EQ(transcript.code, 4);
    }

    TEST(Service, OnPipesInputTheCommandNoLongerReadsIsDropped)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "first";
        request.pipes = true;
        // It reads one byte and closes its input: what is sent after is dropped, and it goes on.
        request.command = "head -c 1; exec 0<&-; sleep 0.3; echo done";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.opened; }, WaitMs));
        ASSERT_TRUE(transcript.stream);
        // A megabyte, past any pipe's buffer, in chunks as gibson-exec sends them.
        ExecInput data;
        data.kind = ExecInput::Kind::Data;
        data.data = std::string(4096, 'x');
        for (int i = 0; i < 256; i++)
        {
            transcript.stream->Write(data);
        }
        ExecInput end;
        end.kind = ExecInput::Kind::EndOfInput;
        transcript.stream->Write(end);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return transcript.finished.load(); }, WaitMs));
        EXPECT_EQ(transcript.output, "xdone\n");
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
            if (progress.confirm)
            {
                progress.confirm(true);
            }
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
        // "<name>:<archive>:ask", the archive one of its own in the private folder.
        const std::string prefix = pair.b.Other()->name + ":" + (pair.b.home / "update/incoming-");
        ASSERT_EQ(pair.b.updates[0].rfind(prefix, 0), 0u) << pair.b.updates[0];
        ASSERT_TRUE(g_str_has_suffix(pair.b.updates[0].c_str(), ".tar.gz:ask")) << pair.b.updates[0];
        const std::string archive = pair.b.updates[0].substr(pair.b.Other()->name.size() + 1,
            pair.b.updates[0].size() - pair.b.Other()->name.size() - 1 - std::string(":ask").size());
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
        g_autoptr(GDir) dir = g_dir_open((pair.b.home / "update").c_str(), 0, nullptr);
        while (const char* name = dir ? g_dir_read_name(dir) : nullptr)
        {
            EXPECT_FALSE(g_str_has_prefix(name, "incoming")) << name;
        }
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
        // touching <home>/alive until stopped; with "hold":"<name>" it adds the
        // name to <home>/order, writes the slots Gibson gave it to
        // <home>/slots-<name> and waits for <home>/release-<name> first; with
        // "nested" it also writes out/fits/run1/fit.json.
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
hold=$(grep -o '"hold":"[a-z0-9]*' "$job/spec.json" | cut -d'"' -f4)
if [ -n "$hold" ]; then
  echo "$hold" >> HOME/order
  printf '%s %s\n' "$GIBSON_NEEDS" "$GIBSON_SLOTS" > HOME/slots-$hold
  echo "holding $hold" >&2
  while [ ! -e HOME/release-$hold ]; do sleep 0.1; done
fi
if grep -q '"wait"' "$job/spec.json"; then
  while true; do touch HOME/alive; sleep 0.1; done
fi
cat "$job/inputs/key.png" > "$job/out/copy.png" 2>/dev/null
printf '{"version":1,"files":[{"name":"copy.png","role":"main"}]}' > "$job/out/result.json"
if grep -q '"nested"' "$job/spec.json"; then
  mkdir -p "$job/out/fits/run1" && printf 'fit' > "$job/out/fits/run1/fit.json"
fi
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

        // b runs the fake worker, so many jobs at once.
        std::function<void(ShareSettings&, TestSupport::TempDir&)> Generator(int jobs, std::map<std::string, int> resources)
        {
            const auto base = Generator();
            return [=](ShareSettings& settings, TestSupport::TempDir& home) {
                base(settings, home);
                settings.genLimits.jobs = jobs;
                settings.genLimits.resources = resources;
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
        // With what is free here, added to the worker's own object.
        EXPECT_EQ(ParseGenCapsReply(reply), std::string("{\"worker\":\"fake\",\"kinds\":[\"image\"],\"slots\":{\"jobs\":{\"limit\":1,\"running\":0,"
                                                        "\"free\":1},\"resources\":{},\"default\":\"cpu\",\"queued\":0}}"));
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

    TEST(Service, FilesAJobPutsInSubfoldersComeBackInTheSameFolders)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        // A file of the user's where a job's file goes is kept; the job's takes a name of its own.
        pair.a.home.MakeFolder("out");
        pair.a.home.MakeFolder("out/fits");
        pair.a.home.MakeFolder("out/fits/run1");
        pair.a.home.MakeFile("out/fits/run1/fit.json", "mine");
        const JobResult result = RunJob(pair, "{\"nested\":true}");
        ASSERT_TRUE(result.outcome.done) << result.outcome.error;
        EXPECT_EQ(result.outcome.files, (std::vector<std::string>{"copy.png", "fits/run1/fit (2).json", "result.json"}));
        EXPECT_EQ(Contents(pair.a.home / "out/fits/run1/fit.json"), "mine");
        EXPECT_EQ(Contents(pair.a.home / "out/fits/run1/fit (2).json"), "fit");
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
        EXPECT_EQ(before->json, "{\"running\":false,\"slots\":{\"jobs\":{\"limit\":1,\"running\":0,\"free\":1},\"resources\":{},\"default\":\"cpu\",\"queued\":0}}");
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

    namespace
    {
        GenStartOutcome StartJob(Machine& from, Machine& to, const std::string& label, const std::string& spec, const std::vector<std::string>& inputs = {},
            const std::vector<std::string>& needs = {})
        {
            GenStartOutcome outcome;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { outcome = GenJob(channel).Start({label, spec, 0, needs}, inputs); }));
            return outcome;
        }

        GenStatusReply Status(Machine& from, Machine& to)
        {
            Fields reply;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { channel.WriteFrame({"GENSTATUS"}) && channel.ReadFrame(reply); }));
            return ParseGenStatusReply(reply).value_or(GenStatusReply{});
        }

        GenStatusReply ListJobs(Machine& from, Machine& to)
        {
            GenStatusReply reply;
            std::string error;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { EXPECT_TRUE(AskGenJobs(channel, reply, error)) << error; }));
            return reply;
        }

        // A job's state in GENJOBS's JSON ("" when it is not listed).
        std::string StateIn(const std::string& json, const std::string& id)
        {
            const size_t at = json.find("{\"id\":\"" + id + "\"");
            const std::string key = "\"state\":\"";
            const size_t state = at == std::string::npos ? std::string::npos : json.find(key, at);
            return state == std::string::npos ? std::string() : json.substr(state + key.size(), json.find('"', state + key.size()) - state - key.size());
        }

        bool WaitForState(Machine& from, Machine& to, const std::string& id, const std::string& state, int waitMs = WaitMs)
        {
            const gint64 end = g_get_monotonic_time() + static_cast<gint64>(waitMs) * 1000;
            while (g_get_monotonic_time() < end)
            {
                if (StateIn(ListJobs(from, to).json, id) == state)
                {
                    return true;
                }
                TestSupport::RunUntil([] { return false; }, 100);
            }
            return false;
        }

        GenOutcome FetchJob(Machine& from, Machine& to, const std::string& id, bool remove, const std::string& out)
        {
            GenOutcome outcome;
            from.home.MakeFolder(out);
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { outcome = GenJob(channel).Fetch(id, remove, from.home / out); }));
            return outcome;
        }

        std::optional<GenJobPhase> CancelJob(Machine& from, Machine& to, const std::string& id, std::string& error)
        {
            std::optional<GenJobPhase> phase;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { phase = CancelGenJob(channel, id, error); }));
            return phase;
        }

        // GENATTACH from line `from` until the job ends; `onLine` sees each line as it comes.
        GenOutcome AttachJob(Machine& from, Machine& to, const std::string& id, uint64_t line, std::vector<std::string>& log,
            const std::function<void(const std::string&)>& onLine = {}, GenAttachReply* opened = nullptr)
        {
            GenOutcome outcome;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) {
                outcome = GenJob(channel).Attach(
                    id, line,
                    [&](const GenAttachReply& reply) {
                        if (opened)
                        {
                            *opened = reply;
                        }
                    },
                    [&](const std::string& text) {
                        log.push_back(text);
                        if (onLine)
                        {
                            onLine(text);
                        }
                    });
            }, WaitMs * 2));
            return outcome;
        }

        // Waits until the fake worker has started on the job held by `name`.
        // The fake worker holds `name`: it wrote its order line and then its slots (the
        // line after), so a test may read slots-<name> as soon as this is true.
        bool Holding(Machine& machine, const std::string& name)
        {
            return TestSupport::RunUntil([&] {
                return Contents(machine.home / "order").find(name + "\n") != std::string::npos &&
                       Contents(machine.home / ("slots-" + name)).ends_with("\n");
            }, WaitMs);
        }

        void Release(Machine& machine, const std::string& name)
        {
            machine.home.MakeFile("release-" + name);
        }
    }

    TEST(Service, ADetachedJobRunsOnWithoutItsCallerAndItsFilesWaitToBeFetched)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        pair.a.home.MakeFile("key.png", std::string("PNG\0data\n", 9));
        const GenStartOutcome started = StartJob(pair.a, pair.b, "fire wall", "{\"hold\":\"one\"}", {pair.a.home / "key.png"});
        ASSERT_TRUE(started.ok) << started.error;
        EXPECT_TRUE(ValidGenJobId(started.id));
        EXPECT_EQ(started.position, 0);
        // The caller is gone; the job runs on, in its folder under jobs/.
        ASSERT_TRUE(Holding(pair.b, "one"));
        EXPECT_EQ(Contents(pair.b.home / "last-job"), pair.b.home / ("jobs/" + started.id));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.generating.empty(); }, WaitMs));
        EXPECT_EQ(pair.b.generating[0], pair.b.Other()->name + ":fire wall");

        // Listed, in GENSTATUS as the running job, and not yet fetchable.
        const GenStatusReply listed = ListJobs(pair.a, pair.b);
        EXPECT_EQ(StateIn(listed.json, started.id), "running");
        EXPECT_NE(listed.text.find(started.id + "  running  fire wall for "), std::string::npos) << listed.text;
        Fields status;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENSTATUS"}) && channel.ReadFrame(status); }));
        const auto parsed = ParseGenStatusReply(status);
        ASSERT_TRUE(parsed);
        EXPECT_NE(parsed->json.find("\"label\":\"fire wall\""), std::string::npos) << parsed->json;
        EXPECT_NE(parsed->json.find("\"job\":\"" + started.id + "\""), std::string::npos) << parsed->json;
        const GenOutcome early = FetchJob(pair.a, pair.b, started.id, true, "early");
        EXPECT_FALSE(early.done);
        EXPECT_EQ(early.error, "That job is still running.");

        // Following it: what it wrote so far, then live until it ends.
        std::vector<std::string> log;
        GenAttachReply opened;
        const GenOutcome followed = AttachJob(pair.a, pair.b, started.id, 0, log, [&](const std::string& line) {
            if (line == "holding one")
            {
                Release(pair.b, "one");
            }
        }, &opened);
        EXPECT_EQ(opened.phase, GenJobPhase::Running);
        ASSERT_TRUE(followed.done) << followed.error;
        EXPECT_EQ(followed.exitCode, 0);
        EXPECT_EQ(log, (std::vector<std::string>{"PROGRESS 0.5 halfway", "holding one", "done"}));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.genEnded.empty(); }, WaitMs));
        EXPECT_NE(pair.b.genEnded[0].find(":fire wall:exit 0"), std::string::npos) << pair.b.genEnded[0];
        EXPECT_FALSE(pair.b.genProgress.empty());

        // Again later, from a line on.
        std::vector<std::string> rest;
        EXPECT_TRUE(AttachJob(pair.a, pair.b, started.id, 2, rest).done);
        EXPECT_EQ(rest, (std::vector<std::string>{"done"}));

        // Fetched and kept, then fetched and removed.
        const GenOutcome kept = FetchJob(pair.a, pair.b, started.id, false, "kept");
        ASSERT_TRUE(kept.done) << kept.error;
        EXPECT_EQ(kept.files, (std::vector<std::string>{"copy.png", "result.json"}));
        EXPECT_EQ(Contents(pair.a.home / "kept/copy.png"), std::string("PNG\0data\n", 9));
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, started.id), "done");
        const GenOutcome taken = FetchJob(pair.a, pair.b, started.id, true, "taken");
        ASSERT_TRUE(taken.done) << taken.error;
        EXPECT_EQ(taken.exitCode, 0);
        EXPECT_EQ(taken.files.size(), 2u);
        EXPECT_FALSE(g_file_test((pair.b.home / ("jobs/" + started.id)).c_str(), G_FILE_TEST_EXISTS));
        EXPECT_EQ(ListJobs(pair.a, pair.b).text, "No detached jobs.");
        const GenOutcome gone = FetchJob(pair.a, pair.b, started.id, true, "gone");
        EXPECT_EQ(gone.error, "No such job on that computer.");
    }

    TEST(Service, DetachedJobsWaitInLineAndCanBeCancelledWaitingOrRunning)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        pair.a.service->SetWatching(true);
        const GenStartOutcome one = StartJob(pair.a, pair.b, "one", "{\"hold\":\"one\"}");
        const GenStartOutcome two = StartJob(pair.a, pair.b, "two", "{\"hold\":\"two\"}");
        const GenStartOutcome three = StartJob(pair.a, pair.b, "three", "{\"hold\":\"three\"}");
        ASSERT_TRUE(one.ok && two.ok && three.ok) << one.error << two.error << three.error;
        EXPECT_EQ(one.position, 0);
        EXPECT_EQ(two.position, 1);
        EXPECT_EQ(three.position, 2);
        ASSERT_TRUE(Holding(pair.b, "one"));

        // Everyone sees the line: GENSTATUS, b's own door, a's view of b.
        Fields status;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENSTATUS"}) && channel.ReadFrame(status); }));
        const auto parsed = ParseGenStatusReply(status);
        ASSERT_TRUE(parsed);
        EXPECT_NE(parsed->json.find("\"queued\":2"), std::string::npos) << parsed->json;
        EXPECT_NE(parsed->text.find("2 queued"), std::string::npos) << parsed->text;
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.peers.empty() && pair.b.peers[0].gen.queued == 2; }, WaitMs));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->gen.running && pair.a.Other()->gen.queued == 2; }, WaitMs));
        GenAttachReply waiting;
        std::vector<std::string> none;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            Fields reply;
            channel.WriteFrame(EncodeGenAttachRequest({three.id, 0}));
            channel.ReadFrame(reply);
            waiting = ParseGenAttachReply(reply).value_or(GenAttachReply{});
        }));
        EXPECT_EQ(waiting.phase, GenJobPhase::Queued);
        EXPECT_EQ(waiting.position, 2);

        // An attached job is turned away while they run and wait, as before.
        const JobResult attached = RunJob(pair, "{}");
        EXPECT_FALSE(attached.outcome.done);
        EXPECT_EQ(attached.outcome.error, "Busy with another job.");

        // A waiting job leaves the line; it never runs.
        std::string error;
        EXPECT_EQ(CancelJob(pair.a, pair.b, three.id, error), GenJobPhase::Cancelled) << error;
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, three.id), "cancelled");
        EXPECT_FALSE(CancelJob(pair.a, pair.b, three.id, error));
        EXPECT_NE(error.find("ended already"), std::string::npos) << error;

        // One ends, so two starts.
        Release(pair.b, "one");
        ASSERT_TRUE(Holding(pair.b, "two"));
        ASSERT_TRUE(WaitForState(pair.a, pair.b, one.id, "done"));
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, two.id), "running");

        // A running job is stopped; what it wrote stays.
        EXPECT_EQ(CancelJob(pair.a, pair.b, two.id, error), GenJobPhase::Cancelled) << error;
        const GenOutcome fetched = FetchJob(pair.a, pair.b, two.id, false, "two");
        EXPECT_FALSE(fetched.done);
        EXPECT_EQ(fetched.error, "Cancelled.");
        EXPECT_EQ(Contents(pair.b.home / "order"), "one\ntwo\n");
        ASSERT_TRUE(TestSupport::RunUntil([&] {
            return std::any_of(pair.b.genEnded.begin(), pair.b.genEnded.end(), [](const std::string& e) { return e.find(":two:Cancelled.") != std::string::npos; });
        }, WaitMs));

        // Stopped from b's own figure, like an attached one.
        const GenStartOutcome four = StartJob(pair.a, pair.b, "four", "{\"hold\":\"four\"}");
        ASSERT_TRUE(four.ok) << four.error;
        EXPECT_EQ(four.position, 0);
        ASSERT_TRUE(Holding(pair.b, "four"));
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.service->StopLocalJob(); }, WaitMs));
        ASSERT_TRUE(WaitForState(pair.a, pair.b, four.id, "cancelled"));
        EXPECT_NE(ListJobs(pair.a, pair.b).text.find("Stopped by that computer's user."), std::string::npos);

        // The slot is free again for an attached job; a job that has ended can be removed, one that has not cannot.
        const JobResult after = RunJob(pair, "{}");
        EXPECT_TRUE(after.outcome.done) << after.outcome.error;
        bool removed = false;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { removed = RemoveGenJob(channel, one.id, error); }));
        EXPECT_TRUE(removed) << error;
        EXPECT_FALSE(g_file_test((pair.b.home / ("jobs/" + one.id)).c_str(), G_FILE_TEST_EXISTS));
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, one.id), "");
    }

    TEST(Service, AnyPairedComputerCanFollowCancelAndFetchAnothersJob)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        // c pairs with b too.
        Machine c;
        ASSERT_TRUE(c.service->Start());
        ASSERT_TRUE(TestSupport::RunUntil([&] {
            return std::any_of(c.peers.begin(), c.peers.end(), [&](const PeerView& v) { return v.fingerprint == pair.b.service->Fingerprint(); });
        }, WaitMs));
        bool finished = false, accepted = false;
        c.service->Pair(pair.b.service->Fingerprint(), [&](const PairProgress& progress) {
            if (progress.confirm)
            {
                progress.confirm(true);
            }
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        ASSERT_TRUE(accepted);

        const GenStartOutcome started = StartJob(pair.a, pair.b, "a's job", "{\"hold\":\"one\"}");
        ASSERT_TRUE(started.ok) << started.error;
        ASSERT_TRUE(Holding(pair.b, "one"));
        const GenStatusReply seen = ListJobs(c, pair.b);
        EXPECT_EQ(StateIn(seen.json, started.id), "running");
        // Said with the name b knows a by, whoever asks.
        EXPECT_NE(seen.json.find("\"for\":" + JsonString(pair.a.service->SelfName()) + ",\"peer\":\"" + pair.a.service->Fingerprint()), std::string::npos)
            << seen.json;
        std::string error;
        EXPECT_EQ(CancelJob(c, pair.b, started.id, error), GenJobPhase::Cancelled) << error;
        std::vector<std::string> log;
        const GenOutcome followed = AttachJob(c, pair.b, started.id, 0, log);
        EXPECT_EQ(followed.error, "Cancelled.");
        // (An interactive shell whose child was killed may add a line of its own.)
        ASSERT_GE(log.size(), 2u);
        EXPECT_EQ(std::vector<std::string>(log.begin(), log.begin() + 2), (std::vector<std::string>{"PROGRESS 0.5 halfway", "holding one"}));
        const GenOutcome fetched = FetchJob(c, pair.b, started.id, true, "out");
        EXPECT_EQ(fetched.error, "Cancelled.");
        EXPECT_EQ(ListJobs(pair.a, pair.b).text, "No detached jobs.");
    }

    TEST(Service, DetachedJobsOutliveGibsonAndAreFoundAgainWhenItStarts)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        const GenStartOutcome fast = StartJob(pair.a, pair.b, "fast", "{}");
        ASSERT_TRUE(fast.ok) << fast.error;
        ASSERT_TRUE(WaitForState(pair.a, pair.b, fast.id, "done"));
        const GenStartOutcome one = StartJob(pair.a, pair.b, "one", "{\"hold\":\"one\"}");
        const GenStartOutcome two = StartJob(pair.a, pair.b, "two", "{\"hold\":\"two\"}");
        ASSERT_TRUE(one.ok && two.ok);
        ASSERT_TRUE(Holding(pair.b, "one"));

        // Gibson goes away; the job does not.
        pair.b.service.reset();
        const std::optional<std::string> pidText = [&]() -> std::optional<std::string> {
            const std::string text = Contents(pair.b.home / ("jobs/" + one.id + "/pid"));
            return text == "<missing>" ? std::nullopt : std::optional{text};
        }();
        ASSERT_TRUE(pidText);
        const pid_t supervisor = static_cast<pid_t>(std::atoi(pidText->c_str()));
        ASSERT_GT(supervisor, 1);
        TestSupport::RunUntil([] { return false; }, 500);
        EXPECT_EQ(kill(supervisor, 0), 0);

        // It comes back, finds the job still running and follows it again; the line is as it was.
        const size_t heard = pair.b.generating.size();
        ASSERT_TRUE(pair.b.Restart());
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.generating.size() > heard; }, WaitMs));
        EXPECT_NE(pair.b.generating.back().find(":one"), std::string::npos) << pair.b.generating.back();
        GenStatusReply listed = ListJobs(pair.a, pair.b);
        EXPECT_EQ(StateIn(listed.json, fast.id), "done");
        EXPECT_EQ(StateIn(listed.json, one.id), "running");
        EXPECT_EQ(StateIn(listed.json, two.id), "queued");

        // Away again, and this time the job dies with no one there (a reboot, an OOM kill).
        pair.b.service.reset();
        kill(-supervisor, SIGKILL);
        TestSupport::RunUntil([&] { return kill(supervisor, 0) != 0; }, WaitMs);
        ASSERT_TRUE(pair.b.Restart());
        ASSERT_TRUE(Holding(pair.b, "two"));
        listed = ListJobs(pair.a, pair.b);
        EXPECT_EQ(StateIn(listed.json, one.id), "failed");
        EXPECT_NE(listed.json.find("while Gibson was not running"), std::string::npos) << listed.json;
        EXPECT_EQ(StateIn(listed.json, two.id), "running");
        Release(pair.b, "two");
        ASSERT_TRUE(WaitForState(pair.a, pair.b, two.id, "done"));

        // What ended before the restarts is still there to fetch.
        const GenOutcome fetched = FetchJob(pair.a, pair.b, fast.id, true, "fast");
        ASSERT_TRUE(fetched.done) << fetched.error;
        EXPECT_EQ(fetched.exitCode, 0);
        EXPECT_NE(Contents(pair.a.home / "fast/result.json").find("\"main\""), std::string::npos);
    }
    // ---- Several jobs at once (gen-jobs, [gen-resources]) ----

    TEST(Service, TwoCpuJobsRunTogetherAndAThirdWaitsForOneToEnd)
    {
        PairedPair pair(Generator(3, {{"cpu", 2}}));
        ASSERT_TRUE(pair.Pair());
        pair.a.service->SetWatching(true);
        const GenStartOutcome one = StartJob(pair.a, pair.b, "one", "{\"hold\":\"one\"}");
        const GenStartOutcome two = StartJob(pair.a, pair.b, "two", "{\"hold\":\"two\"}");
        const GenStartOutcome three = StartJob(pair.a, pair.b, "three", "{\"hold\":\"three\"}");
        ASSERT_TRUE(one.ok && two.ok && three.ok) << one.error << two.error << three.error;
        // Naming nothing, each needs one of the two cpu slots: two start, the third waits.
        EXPECT_EQ(one.position, 0);
        EXPECT_EQ(two.position, 0);
        EXPECT_EQ(three.position, 1);
        ASSERT_TRUE(Holding(pair.b, "one"));
        ASSERT_TRUE(Holding(pair.b, "two"));
        // Each worker was told its own slot.
        EXPECT_EQ(Contents(pair.b.home / "slots-one"), "cpu cpu:0/2\n");
        EXPECT_EQ(Contents(pair.b.home / "slots-two"), "cpu cpu:1/2\n");

        // Listed together; GENSTATUS has both, and the slots.
        const GenStatusReply listed = ListJobs(pair.a, pair.b);
        EXPECT_EQ(StateIn(listed.json, one.id), "running");
        EXPECT_EQ(StateIn(listed.json, two.id), "running");
        EXPECT_EQ(StateIn(listed.json, three.id), "queued");
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.service->Peers().size() > 0 && !pair.b.service->Peers()[0].otherGen.empty(); }, WaitMs));
        const GenStatusReply status = Status(pair.a, pair.b);
        EXPECT_NE(status.json.find("\"jobs\":[{\"label\":\"one\""), std::string::npos) << status.json;
        EXPECT_NE(status.json.find("},{\"label\":\"two\""), std::string::npos) << status.json;
        EXPECT_NE(status.json.find("\"slots\":{\"jobs\":{\"limit\":3,\"running\":2,\"free\":1},\"resources\":{\"cpu\":{\"limit\":2,\"used\":2,\"free\":0}}"),
            std::string::npos) << status.json;
        EXPECT_EQ(status.text.rfind("Running 2 of 3 jobs · cpu 2 of 2 · 1 queued\none for ", 0), 0u) << status.text;
        EXPECT_NE(status.text.find("\ntwo for "), std::string::npos) << status.text;

        // b's pad, a's view of b, and b's notifications: one each.
        ASSERT_TRUE(TestSupport::RunUntil([&] { return !pair.b.peers.empty() && pair.b.peers[0].otherGen.size() == 1; }, WaitMs));
        EXPECT_EQ(pair.b.peers[0].gen.label, "one");
        EXPECT_EQ(pair.b.peers[0].otherGen[0].label, "two");
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && pair.a.Other()->otherGen.size() == 1 && pair.a.Other()->gen.queued == 1; }, WaitMs));
        EXPECT_EQ(pair.a.Other()->gen.limit, 3);
        EXPECT_EQ(pair.a.Other()->otherGen[0].label, "two");
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.b.generatingJobs.size() >= 2; }, WaitMs));
        EXPECT_NE(pair.b.generatingJobs[0], pair.b.generatingJobs[1]);

        // One ends: the third starts in the slot it freed, beside the other.
        Release(pair.b, "one");
        ASSERT_TRUE(Holding(pair.b, "three"));
        ASSERT_TRUE(WaitForState(pair.a, pair.b, one.id, "done"));
        EXPECT_EQ(Contents(pair.b.home / "slots-three"), "cpu cpu:0/2\n");
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, two.id), "running");
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, three.id), "running");

        // A running one is cancelled; the one beside it runs on.
        std::string error;
        EXPECT_EQ(CancelJob(pair.a, pair.b, two.id, error), GenJobPhase::Cancelled) << error;
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, three.id), "running");
        Release(pair.b, "three");
        ASSERT_TRUE(WaitForState(pair.a, pair.b, three.id, "done"));
        // One and two started together (in either order), three after.
        const std::string order = Contents(pair.b.home / "order");
        EXPECT_TRUE(order == "one\ntwo\nthree\n" || order == "two\none\nthree\n") << order;
        ASSERT_TRUE(TestSupport::RunUntil([&] { return pair.a.Other() && !pair.a.Other()->gen.running && pair.a.Other()->otherGen.empty(); }, WaitMs));
    }

    TEST(Service, AGpuJobRunsBesideCpuJobsAndAFittingJobPassesAWaitingOne)
    {
        // One GPU, two CPU slots, three jobs at once.
        PairedPair pair(Generator(3, {{"gpu", 1}, {"cpu", 2}}));
        ASSERT_TRUE(pair.Pair());
        // A training on the GPU, its needs in its spec (as an older gibson-gen sends it: four fields).
        const GenStartOutcome training = StartJob(pair.a, pair.b, "training", "{\"hold\":\"g1\",\"needs\":\"gpu\"}");
        ASSERT_TRUE(training.ok) << training.error;
        EXPECT_EQ(training.position, 0);
        ASSERT_TRUE(Holding(pair.b, "g1"));
        EXPECT_EQ(Contents(pair.b.home / "slots-g1"), "gpu gpu:0/1\n");
        // A CPU job runs beside it.
        const GenStartOutcome c1 = StartJob(pair.a, pair.b, "c1", "{\"hold\":\"c1\"}");
        ASSERT_TRUE(c1.ok) << c1.error;
        EXPECT_EQ(c1.position, 0);
        ASSERT_TRUE(Holding(pair.b, "c1"));
        // A second GPU job waits for the GPU; a CPU job sent after it starts ahead of it.
        const GenStartOutcome g2 = StartJob(pair.a, pair.b, "g2", "{\"hold\":\"g2\"}", {}, {"gpu"});
        const GenStartOutcome c2 = StartJob(pair.a, pair.b, "c2", "{\"hold\":\"c2\"}");
        ASSERT_TRUE(g2.ok && c2.ok) << g2.error << c2.error;
        EXPECT_FALSE(g2.needsDropped);
        EXPECT_EQ(g2.position, 1);
        EXPECT_EQ(c2.position, 0);
        ASSERT_TRUE(Holding(pair.b, "c2"));
        // Three run: the rest wait, in order.
        const GenStartOutcome c3 = StartJob(pair.a, pair.b, "c3", "{\"hold\":\"c3\"}");
        const GenStartOutcome g3 = StartJob(pair.a, pair.b, "g3", "{\"hold\":\"g3\"}", {}, {"gpu"});
        EXPECT_EQ(c3.position, 2);
        EXPECT_EQ(g3.position, 3);
        const GenStatusReply listed = ListJobs(pair.a, pair.b);
        EXPECT_NE(listed.text.find("#1 · g2 for "), std::string::npos) << listed.text;
        EXPECT_NE(listed.text.find("needs gpu"), std::string::npos) << listed.text;
        // An attached job has no room now; it is turned away, as ever.
        EXPECT_EQ(RunJob(pair, "{}").outcome.error, "Busy with another job.");

        // A waiting job is cancelled out of the line, with others running.
        std::string error;
        EXPECT_EQ(CancelJob(pair.a, pair.b, g3.id, error), GenJobPhase::Cancelled) << error;
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, g3.id), "cancelled");

        // A CPU job ends: the GPU job still waits for the GPU; the next CPU job takes the slot.
        Release(pair.b, "c1");
        ASSERT_TRUE(Holding(pair.b, "c3"));
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, g2.id), "queued");
        // The training ends: the job that was passed starts at once, not starved.
        Release(pair.b, "g1");
        ASSERT_TRUE(Holding(pair.b, "g2"));
        EXPECT_EQ(Contents(pair.b.home / "slots-g2"), "gpu gpu:0/1\n");
        EXPECT_EQ(Contents(pair.b.home / "order"), "g1\nc1\nc2\nc3\ng2\n");
        for (const char* name : {"c2", "c3", "g2"})
        {
            Release(pair.b, name);
        }
        ASSERT_TRUE(WaitForState(pair.a, pair.b, g2.id, "done"));

        // A job that needs what this computer does not offer is refused at once, with why.
        PairedPair other(Generator(2, {{"gpu", 0}}));
        ASSERT_TRUE(other.Pair());
        const GenStartOutcome refused = StartJob(other.a, other.b, "gpu", "{}", {}, {"gpu"});
        EXPECT_FALSE(refused.ok);
        EXPECT_EQ(refused.error, "That computer runs no jobs that need gpu (gpu = 0 in its gibson.conf).");
        Fields reply;
        ASSERT_TRUE(OnConnection(other.a, other.b, [&](Channel& channel) { channel.WriteFrame({"GENCAPS"}) && channel.ReadFrame(reply); }));
        const std::optional<std::string> caps = ParseGenCapsReply(reply);
        ASSERT_TRUE(caps);
        EXPECT_NE(caps->find("\"slots\":{\"jobs\":{\"limit\":2,\"running\":0,\"free\":2},\"resources\":{\"gpu\":{\"limit\":0,\"used\":0,\"free\":0}}"),
            std::string::npos) << *caps;
    }

    TEST(Service, AnAttachedJobRunsBesideADetachedOneAndAFigureStopsOnlyItsJobs)
    {
        PairedPair pair(Generator(2, std::map<std::string, int>{}));
        ASSERT_TRUE(pair.Pair());
        const GenStartOutcome one = StartJob(pair.a, pair.b, "one", "{\"hold\":\"one\"}");
        ASSERT_TRUE(one.ok) << one.error;
        ASSERT_TRUE(Holding(pair.b, "one"));
        // Room for one more: an attached job runs, and comes back.
        const JobResult beside = RunJob(pair, "{}");
        ASSERT_TRUE(beside.outcome.done) << beside.outcome.error;
        EXPECT_EQ(beside.outcome.exitCode, 0);
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, one.id), "running");

        // Two detached jobs fill it: stopping a figure with none of them stops nothing.
        const GenStartOutcome two = StartJob(pair.a, pair.b, "two", "{\"hold\":\"two\"}");
        ASSERT_TRUE(two.ok && two.position == 0) << two.error;
        ASSERT_TRUE(Holding(pair.b, "two"));
        EXPECT_EQ(RunJob(pair, "{}").outcome.error, "Busy with another job.");
        ASSERT_TRUE(TestSupport::RunUntil([&] {
            const auto running = pair.b.service->Peers();
            return !running.empty() && running[0].otherGen.size() == 1 && running[0].gen.worker == "fake" && running[0].otherGen[0].worker == "fake";
        }, WaitMs));
        EXPECT_FALSE(pair.b.service->StopLocalJob("slow"));
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, two.id), "running");
        // The fake worker's figure has both.
        EXPECT_TRUE(pair.b.service->StopLocalJob("fake"));
        ASSERT_TRUE(WaitForState(pair.a, pair.b, one.id, "cancelled"));
        ASSERT_TRUE(WaitForState(pair.a, pair.b, two.id, "cancelled"));
    }

    TEST(Service, NeedsAreLeftOutForAnOlderGibsonWhichRunsOneJobAtATime)
    {
        // An older Gibson: GEN and GENSTART with four fields only, anything else unknown.
        TestSupport::TempDir home;
        Identity server, client;
        ASSERT_TRUE(server.LoadOrCreate(home / "server"));
        ASSERT_TRUE(client.LoadOrCreate(home / "client"));
        std::mutex mutex;
        std::vector<Fields> seen;
        Listener listener;
        const uint16_t port = listener.Start(server, [&](Channel& channel, const std::string&) {
            Fields request;
            while (channel.ReadFrame(request))
            {
                {
                    std::lock_guard lock(mutex);
                    seen.push_back(request);
                }
                if (request.size() != 4)
                {
                    channel.WriteFrame({"ERR", "unknown request"});
                    continue;
                }
                if (request[0] == "GENSTART")
                {
                    channel.WriteFrame({"OK", "oldjob0001"});
                    channel.WriteFrame({"STARTED", "oldjob0001"});
                    continue;
                }
                channel.WriteFrame({"OK"});
                channel.WriteFrame({"LOG", HexEncode("ran")});
                channel.WriteFrame({"DONE", "0"});
                return;
            }
        });
        ASSERT_NE(port, 0);
        GenStartOutcome started, plain;
        GenOutcome ran;
        std::vector<std::string> log;
        std::atomic<bool> done{false};
        std::thread caller([&] {
            std::string error;
            auto connect = [&] { return std::unique_ptr<Channel>(Channel::Connect("127.0.0.1", port, client, server.Fingerprint(), error)); };
            if (auto channel = connect())
            {
                started = GenJob(*channel).Start({"train", "{}", 0, {"gpu"}}, {});
                plain = GenJob(*channel).Start({"plain", "{}", 0}, {});
            }
            home.MakeFolder("out");
            if (auto channel = connect())
            {
                ran = GenJob(*channel).Run({"render", "{}", 0, {"cpu", "gpu"}}, {}, home / "out", [&](const std::string& line) { log.push_back(line); });
            }
            done = true;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return done.load(); }, WaitMs));
        caller.join();
        listener.Stop();

        // Asked again without them: it took the job, as one more in its line of one.
        EXPECT_TRUE(started.ok) << started.error;
        EXPECT_EQ(started.id, "oldjob0001");
        EXPECT_TRUE(started.needsDropped);
        EXPECT_TRUE(plain.ok) << plain.error;
        EXPECT_FALSE(plain.needsDropped);
        EXPECT_TRUE(ran.done) << ran.error;
        EXPECT_TRUE(ran.needsDropped);
        EXPECT_EQ(log, std::vector<std::string>{"ran"});
        std::lock_guard lock(mutex);
        ASSERT_EQ(seen.size(), 5u);
        EXPECT_EQ(seen[0].size(), 5u);
        EXPECT_EQ(seen[0][4], "gpu");
        EXPECT_EQ(seen[1].size(), 4u);
        // Naming nothing, it is asked once, as before.
        EXPECT_EQ(seen[2][0], "GENSTART");
        EXPECT_EQ(seen[2].size(), 4u);
        EXPECT_EQ(seen[3], (Fields{"GEN", HexEncode("render"), HexEncode("{}"), "0", "cpu,gpu"}));
        EXPECT_EQ(seen[4].size(), 4u);
    }

    namespace
    {
        // A UDP port nobody uses, so a machine on it hears no one else's beacons.
        uint16_t LonelyBeaconPort()
        {
            g_autoptr(GSocket) probe = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_DEFAULT, nullptr);
            g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
            g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, 0);
            if (probe == nullptr || !g_socket_bind(probe, address, FALSE, nullptr))
            {
                return 0;
            }
            g_autoptr(GSocketAddress) bound = g_socket_get_local_address(probe, nullptr);
            return bound ? g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(bound)) : 0;
        }
    }

    TEST(Service, AComputerAddedByAddressGetsADoorPairsAndLinks)
    {
        // Two machines that cannot hear each other's beacons, as across the internet.
        Machine server{true, UpdatePolicy::Ask, [](ShareSettings& settings, TestSupport::TempDir&) { settings.beaconPort = LonelyBeaconPort(); }};
        ASSERT_TRUE(server.service->Start());
        const std::string entry = "127.0.0.1:" + std::to_string(server.service->Port());
        Machine desk{true, UpdatePolicy::Ask, [&](ShareSettings& settings, TestSupport::TempDir&) {
            settings.beaconPort = LonelyBeaconPort();
            settings.hosts = [entry] { return std::vector<std::string>{entry}; };
        }};
        ASSERT_TRUE(desk.service->Start());

        ASSERT_TRUE(TestSupport::RunUntil([&] { return desk.Other() != nullptr; }, WaitMs));
        EXPECT_EQ(desk.Other()->fingerprint, server.service->Fingerprint());
        EXPECT_EQ(desk.Other()->host, entry);
        EXPECT_EQ(desk.Other()->state, PeerState::Unpaired);
        // The server heard nothing of the desk: no beacon reached it.
        EXPECT_EQ(server.Other(), nullptr);

        bool finished = false, accepted = false;
        desk.service->Pair(server.service->Fingerprint(), [&](const PairProgress& progress) {
            if (progress.confirm)
            {
                progress.confirm(true);
            }
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished; }, WaitMs));
        ASSERT_TRUE(accepted);
        ASSERT_EQ(server.prompts.size(), 1u);
        EXPECT_TRUE(TestSupport::RunUntil([&] { return Sees(desk, PeerState::Online) && Sees(server, PeerState::Online); }, WaitMs));

        // Paired, it browses like any other.
        bool listed = false, ok = false;
        desk.service->List(server.service->Fingerprint(), "", [&](RemoteListing listing) {
            listed = true;
            ok = listing.ok;
        });
        ASSERT_TRUE(TestSupport::RunUntil([&] { return listed; }, WaitMs));
        EXPECT_TRUE(ok);
    }

    TEST(Service, AnAddressThatAnswersNothingMakesNoDoor)
    {
        Machine desk{true, UpdatePolicy::Ask, [](ShareSettings& settings, TestSupport::TempDir&) {
            settings.beaconPort = LonelyBeaconPort();
            settings.hosts = [] { return std::vector<std::string>{"127.0.0.1:1", "not a host!"}; };
        }};
        ASSERT_TRUE(desk.service->Start());
        TestSupport::RunUntil([] { return false; }, 1500);
        EXPECT_EQ(desk.Other(), nullptr);
    }
}
