#include "ServiceFixture.h"
#include "GenFixture.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

namespace Gibson
{
    TEST(Service, AJobRunsOnThePairedComputerAndItsFilesComeBack)
    {
        PairedPair pair(Generator());
        ASSERT_TRUE(pair.Pair());
        pair.a.home.MakeFile("key.png", std::string("PNG\0data\n", 9));
        const JobResult result = RunJob(pair, "{\"id\":\"fire-wall-clip\"}", {pair.a.home / "key.png"});
        ASSERT_TRUE(result.outcome.done) << result.outcome.error;
        // All of it went: a failure from here would not be passed on to another computer.
        EXPECT_TRUE(result.outcome.sent);
        EXPECT_EQ(result.outcome.exitCode, 0);
        EXPECT_EQ(result.outcome.files, (std::vector<std::string>{"copy.png", "result.json"}));
        EXPECT_EQ(Contents(pair.a.home / "out/copy.png"), std::string("PNG\0data\n", 9));
        EXPECT_NE(Contents(pair.a.home / "out/result.json").find("\"main\""), std::string::npos);
        EXPECT_EQ(result.log, (std::vector<std::string>{"PROGRESS 0.5 halfway", "done"}));
        ASSERT_EVENTUALLY([&] { return !pair.b.generating.empty(); });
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
                                                        "\"free\":1},\"resources\":{},\"default\":\"cpu\",\"queued\":0,\"capabilities\":{},\"services\":[]}}"));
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
                std::unique_ptr<Channel> other(Channel::Connect("127.0.0.1", pair.b.settings.sshPort, "", identity, pair.b.service->Fingerprint(), error));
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
        ASSERT_EVENTUALLY([&] { return pair.b.service->BeingWatched(); });
        Fields idle, during;
        pair.a.home.MakeFolder("out");
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            Identity identity;
            identity.LoadOrCreate(pair.a.home / "data/identity");
            auto ask = [&](Fields& reply) {
                std::string error;
                std::unique_ptr<Channel> other(Channel::Connect("127.0.0.1", pair.b.settings.sshPort, "", identity, pair.b.service->Fingerprint(), error));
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
        EXPECT_EQ(before->json, "{\"running\":false,\"slots\":{\"jobs\":{\"limit\":1,\"running\":0,\"free\":1},\"resources\":{},\"default\":\"cpu\",\"queued\":0,\"capabilities\":{},\"services\":[]}}");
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
        ASSERT_EVENTUALLY([&] { return !pair.b.genEnded.empty(); });
        EXPECT_NE(pair.b.genEnded[0].find(":waits:Cancelled."), std::string::npos) << pair.b.genEnded[0];
        ASSERT_FALSE(pair.a.genSeen.empty());
        EXPECT_EQ(pair.a.genSeen.back().label, "waits");
        EXPECT_FLOAT_EQ(pair.a.genSeen.back().progress, 0.5f);
        EXPECT_EQ(pair.a.genSeen.back().message, "halfway");
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && !pair.a.Other()->gen.running; });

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
        ASSERT_EVENTUALLY([&] { return !pair.b.peers.empty() && pair.b.peers[0].workers.size() == 2; });
        EXPECT_EQ(pair.b.peers[0].workers[1], (PeerWorker{"slow", false, "no model", ""}));
        // a's window shows b: the workers come with the subscription.
        pair.a.service->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->workers.size() == 2; });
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
        ASSERT_EVENTUALLY([&] { return !pair.b.genEnded.empty(); });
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
        ASSERT_EVENTUALLY([&] { return !pair.b.generating.empty(); });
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
        ASSERT_EVENTUALLY([&] { return !pair.b.genEnded.empty(); });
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
        ASSERT_EVENTUALLY([&] { return !pair.b.peers.empty() && pair.b.peers[0].gen.queued == 2; });
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->gen.running && pair.a.Other()->gen.queued == 2; });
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
        // Turned away before anything went: another computer may take it (gibson-gen --peer auto).
        EXPECT_FALSE(attached.outcome.sent);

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
        ASSERT_EVENTUALLY([&] {
            return std::any_of(pair.b.genEnded.begin(), pair.b.genEnded.end(), [](const std::string& e) { return e.find(":two:Cancelled.") != std::string::npos; });
        });

        // Stopped from b's own figure, like an attached one.
        const GenStartOutcome four = StartJob(pair.a, pair.b, "four", "{\"hold\":\"four\"}");
        ASSERT_TRUE(four.ok) << four.error;
        EXPECT_EQ(four.position, 0);
        ASSERT_TRUE(Holding(pair.b, "four"));
        ASSERT_EVENTUALLY([&] { return pair.b.service->StopLocalJob(); });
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
        ASSERT_EVENTUALLY([&] {
            return std::any_of(c.peers.begin(), c.peers.end(), [&](const PeerView& v) { return v.fingerprint == pair.b.service->Fingerprint(); });
        });
        bool finished = false, accepted = false;
        c.service->Pair(pair.b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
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
        ASSERT_EVENTUALLY([&] { return pair.b.generating.size() > heard; });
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
        ASSERT_EVENTUALLY([&] { return pair.b.service->Peers().size() > 0 && !pair.b.service->Peers()[0].otherGen.empty(); });
        const GenStatusReply status = Status(pair.a, pair.b);
        EXPECT_NE(status.json.find("\"jobs\":[{\"label\":\"one\""), std::string::npos) << status.json;
        EXPECT_NE(status.json.find("},{\"label\":\"two\""), std::string::npos) << status.json;
        EXPECT_NE(status.json.find("\"slots\":{\"jobs\":{\"limit\":3,\"running\":2,\"free\":1},\"resources\":{\"cpu\":{\"limit\":2,\"used\":2,\"free\":0}}"),
            std::string::npos) << status.json;
        EXPECT_EQ(status.text.rfind("Running 2 of 3 jobs · cpu 2 of 2 · 1 queued\none for ", 0), 0u) << status.text;
        EXPECT_NE(status.text.find("\ntwo for "), std::string::npos) << status.text;

        // b's pad, a's view of b, and b's notifications: one each.
        ASSERT_EVENTUALLY([&] { return !pair.b.peers.empty() && pair.b.peers[0].otherGen.size() == 1; });
        EXPECT_EQ(pair.b.peers[0].gen.label, "one");
        EXPECT_EQ(pair.b.peers[0].otherGen[0].label, "two");
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->otherGen.size() == 1 && pair.a.Other()->gen.queued == 1; });
        EXPECT_EQ(pair.a.Other()->gen.limit, 3);
        EXPECT_EQ(pair.a.Other()->otherGen[0].label, "two");
        ASSERT_EVENTUALLY([&] { return pair.b.generatingJobs.size() >= 2; });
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
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && !pair.a.Other()->gen.running && pair.a.Other()->otherGen.empty(); });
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
        ASSERT_EVENTUALLY([&] {
            const auto running = pair.b.service->Peers();
            return !running.empty() && running[0].otherGen.size() == 1 && running[0].gen.worker == "fake" && running[0].otherGen[0].worker == "fake";
        });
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
        TestSupport::InstallFakeSsh();
        Identity server, client;
        ASSERT_TRUE(server.LoadOrCreate(home / "server"));
        ASSERT_TRUE(client.LoadOrCreate(home / "client"));
        const uint16_t port = TestSupport::NextSshPort();
        std::mutex mutex;
        std::vector<Fields> seen;
        Listener listener;
        ASSERT_TRUE(listener.Start(server, [&](Channel& channel, const std::string&) {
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
        }, TestSupport::SocketFor(port)));
        GenStartOutcome started, plain;
        GenOutcome ran;
        std::vector<std::string> log;
        std::atomic<bool> done{false};
        std::thread caller([&] {
            std::string error;
            auto connect = [&] { return std::unique_ptr<Channel>(Channel::Connect("127.0.0.1", port, "", client, server.Fingerprint(), error)); };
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
        ASSERT_EVENTUALLY([&] { return done.load(); });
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

    // ---- Capabilities ([gen-capabilities]) ----

    TEST(Service, AJobRequiringWhatTheComputerDoesNotOfferIsRefusedAtOnce)
    {
        const auto base = Generator(2, std::map<std::string, int>{});
        PairedPair pair([&](ShareSettings& settings, TestSupport::TempDir& home) {
            base(settings, home);
            settings.genLimits.capabilities = {{"blender", "Blender 5.3"}, {"strata-vision", "openai:q@http://{host}:8080/v1"}};
        });
        ASSERT_TRUE(pair.Pair());
        const std::string refusal = "That computer does not offer comfyui-qwen-image; it offers: blender, strata-vision.";

        // Attached, by <requires> or by the spec's "requires": refused before anything runs.
        GenOutcome attached;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenRequest request{"image", "{}", 0};
            request.required = {"blender", "comfyui-qwen-image"};
            attached = GenJob(channel).Run(request, {}, pair.a.home / "out", {});
        }));
        EXPECT_FALSE(attached.done);
        EXPECT_EQ(attached.error, refusal);
        const JobResult inSpec = RunJob(pair, "{\"requires\":[\"comfyui-qwen-image\"]}");
        EXPECT_FALSE(inSpec.outcome.done);
        EXPECT_EQ(inSpec.outcome.error, refusal);
        EXPECT_FALSE(g_file_test((pair.b.home / "last-job").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(pair.b.generating.empty());

        // Detached: refused too, not kept waiting.
        GenStartOutcome started;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenRequest request{"image", "{}", 0, {"gpu"}};
            request.required = {"comfyui-qwen-image"};
            started = GenJob(channel).Start(request, {});
        }));
        EXPECT_FALSE(started.ok);
        EXPECT_EQ(started.error, refusal);
        EXPECT_EQ(ListJobs(pair.a, pair.b).json.find("\"id\""), std::string::npos);

        // What it offers runs, beside a need; the requirement takes no slot.
        GenStartOutcome render;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenRequest request{"render", "{\"hold\":\"r1\"}", 0, {"gpu"}};
            request.required = {"blender"};
            render = GenJob(channel).Start(request, {});
        }));
        ASSERT_TRUE(render.ok) << render.error;
        ASSERT_TRUE(Holding(pair.b, "r1"));
        EXPECT_EQ(Contents(pair.b.home / "slots-r1"), "gpu gpu:0\n");
        Release(pair.b, "r1");
        ASSERT_TRUE(WaitForState(pair.a, pair.b, render.id, "done"));

        // Status and caps say what it offers, under the slots.
        const std::string offered = "\"capabilities\":{\"blender\":\"Blender 5.3\",\"strata-vision\":\"openai:q@http://{host}:8080/v1\"},\"services\":[]}";
        EXPECT_NE(Status(pair.a, pair.b).json.find(offered), std::string::npos);
        Fields reply;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENCAPS"}) && channel.ReadFrame(reply); }));
        EXPECT_NE(ParseGenCapsReply(reply).value_or("").find(offered), std::string::npos);
    }

    TEST(Service, AJobThatRequiresSomethingIsNotSentWithoutItToAnOlderGibson)
    {
        // A Gibson from before capabilities: four or five fields; it does not know six (nor, here, the rest).
        TestSupport::TempDir home;
        TestSupport::InstallFakeSsh();
        Identity server, client;
        ASSERT_TRUE(server.LoadOrCreate(home / "server"));
        ASSERT_TRUE(client.LoadOrCreate(home / "client"));
        const uint16_t port = TestSupport::NextSshPort();
        std::mutex mutex;
        std::vector<Fields> seen;
        Listener listener;
        ASSERT_TRUE(listener.Start(server, [&](Channel& channel, const std::string&) {
            Fields request;
            while (channel.ReadFrame(request))
            {
                {
                    std::lock_guard lock(mutex);
                    seen.push_back(request);
                }
                channel.WriteFrame({"ERR", "unknown request"});
            }
        }, TestSupport::SocketFor(port)));
        GenStartOutcome started;
        GenOutcome ran;
        std::atomic<bool> done{false};
        std::thread caller([&] {
            std::string error;
            if (auto channel = std::unique_ptr<Channel>(Channel::Connect("127.0.0.1", port, "", client, server.Fingerprint(), error)))
            {
                GenRequest request{"render", "{}", 0, {"gpu"}};
                request.required = {"blender"};
                started = GenJob(*channel).Start(request, {});
                home.MakeFolder("out");
                ran = GenJob(*channel).Run(request, {}, home / "out", {});
            }
            done = true;
        });
        ASSERT_EVENTUALLY([&] { return done.load(); });
        caller.join();
        listener.Stop();
        EXPECT_FALSE(started.ok);
        EXPECT_EQ(started.error, OlderThanCapabilities);
        EXPECT_FALSE(started.needsDropped);
        EXPECT_FALSE(ran.done);
        EXPECT_EQ(ran.error, OlderThanCapabilities);
        // Asked once each, never again without what it requires.
        std::lock_guard lock(mutex);
        ASSERT_EQ(seen.size(), 2u);
        EXPECT_EQ(seen[0], (Fields{"GENSTART", HexEncode("render"), HexEncode("{}"), "0", "gpu", "blender"}));
        EXPECT_EQ(seen[1][0], "GEN");
    }

    TEST(Service, ChangedCapabilitiesCountAtOnceWithoutARestart)
    {
        // As gibson.conf says them now (Config::GenCapabilitiesReader in Gibson): changed while it runs.
        auto offered = std::make_shared<std::pair<std::mutex, GenCapabilities>>();
        offered->second = {{"blender", "Blender 5.3"}};
        const auto base = Generator(2, std::map<std::string, int>{});
        PairedPair pair([&](ShareSettings& settings, TestSupport::TempDir& home) {
            base(settings, home);
            // What it was started with; the reader wins.
            settings.genLimits.capabilities = {{"stale", "read at start"}};
            settings.genCapabilities = [offered] {
                std::lock_guard lock(offered->first);
                return offered->second;
            };
        });
        ASSERT_TRUE(pair.Pair());
        const auto start = [&](const std::vector<std::string>& required) {
            GenStartOutcome outcome;
            EXPECT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
                GenRequest request{"job", "{}", 0};
                request.required = required;
                outcome = GenJob(channel).Start(request, {});
            }));
            return outcome;
        };
        EXPECT_NE(Status(pair.a, pair.b).json.find("\"capabilities\":{\"blender\":\"Blender 5.3\"}"), std::string::npos);
        EXPECT_EQ(start({"comfyui-qwen-image"}).error, "That computer does not offer comfyui-qwen-image; it offers: blender.");

        {
            std::lock_guard lock(offered->first);
            offered->second = {{"comfyui-qwen-image", "ComfyUI 0.44"}};
        }
        // Status, caps and jobs all see the new set at once.
        EXPECT_NE(Status(pair.a, pair.b).json.find("\"capabilities\":{\"comfyui-qwen-image\":\"ComfyUI 0.44\"}"), std::string::npos);
        Fields reply;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENCAPS"}) && channel.ReadFrame(reply); }));
        EXPECT_NE(ParseGenCapsReply(reply).value_or("").find("\"capabilities\":{\"comfyui-qwen-image\":\"ComfyUI 0.44\"}"), std::string::npos);
        const GenStartOutcome comfy = start({"comfyui-qwen-image"});
        EXPECT_TRUE(comfy.ok) << comfy.error;
        EXPECT_EQ(start({"blender"}).error, "That computer does not offer blender; it offers: comfyui-qwen-image.");
        GenOutcome attached;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            GenRequest request{"image", "{}", 0};
            request.required = {"blender"};
            attached = GenJob(channel).Run(request, {}, pair.a.home / "out", {});
        }));
        EXPECT_EQ(attached.error, "That computer does not offer blender; it offers: comfyui-qwen-image.");
        ASSERT_TRUE(WaitForState(pair.a, pair.b, comfy.id, "done"));
    }

    // Services jobs leave running: declared by a SERVICE line, kept by their port, holding their slots, stopped on request.
    namespace
    {
        // A server's port: something listening on 127.0.0.1, on a port the system picked.
        struct Port
        {
            Port()
            {
                fd = socket(AF_INET, SOCK_STREAM, 0);
                sockaddr_in address{};
                address.sin_family = AF_INET;
                address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                socklen_t size = sizeof(address);
                if (fd >= 0 && bind(fd, reinterpret_cast<sockaddr*>(&address), size) == 0 && listen(fd, 8) == 0 &&
                    getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size) == 0)
                {
                    number = ntohs(address.sin_port);
                }
            }
            ~Port() { Close(); }
            // The server goes away.
            void Close()
            {
                if (fd >= 0)
                {
                    close(fd);
                    fd = -1;
                }
            }
            std::string Text() const { return std::to_string(number); }
            int fd{-1};
            int number{};
        };

        // b runs two jobs at once and has one GPU; its services are tried every 0.1 s, may take
        // `start` seconds to answer and are gone half a second after they stop.
        std::function<void(ShareSettings&, TestSupport::TempDir&)> ServiceHost(double start = 60)
        {
            const auto base = Generator(2, std::map<std::string, int>{{"gpu", 1}});
            return [=](ShareSettings& settings, TestSupport::TempDir& home) {
                base(settings, home);
                settings.genServiceTimes = {start, 0.5, 100};
            };
        }

        std::string StatusJson(PairedPair& pair)
        {
            return Status(pair.a, pair.b).json;
        }

        bool Lists(PairedPair& pair, const std::string& text)
        {
            return StatusJson(pair).find(text) != std::string::npos;
        }

        constexpr const char* GpuTaken = "\"gpu\":{\"limit\":1,\"used\":1,\"free\":0}";
        constexpr const char* GpuFree = "\"gpu\":{\"limit\":1,\"used\":0,\"free\":1}";

        // The GPU slots this computer's own figures show (violet when free).
        int OwnGpuSlots(const Machine& machine)
        {
            for (const PeerView& view : machine.peers)
            {
                if (view.self)
                {
                    return view.gen.gpuSlots;
                }
            }
            return -1;
        }

        std::optional<int> StopService(PairedPair& pair, const std::string& name, std::string& output, std::string& error)
        {
            std::optional<int> code;
            EXPECT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { code = StopGenService(channel, name, output, error); }));
            return code;
        }
    }

    TEST(Service, AServiceAJobLeftRunningHoldsItsSlotsWhileItsPortAnswers)
    {
        Port server;
        ASSERT_GT(server.number, 0);
        PairedPair pair(ServiceHost());
        ASSERT_TRUE(pair.Pair());
        // `strata launch`: starts the server and ends.
        const GenStartOutcome launch = StartJob(pair.a, pair.b, "strata launch", "{\"service\":\"strata " + server.Text() + " needs=gpu\"}");
        ASSERT_TRUE(launch.ok) << launch.error;
        ASSERT_TRUE(WaitForState(pair.a, pair.b, launch.id, "done"));

        // It is shown, up, and holds the GPU: no job runs, yet the GPU is taken.
        ASSERT_EVENTUALLY([&] { return Lists(pair, "\"state\":\"up\""); });
        const GenStatusReply status = Status(pair.a, pair.b);
        EXPECT_NE(status.json.find(GpuTaken), std::string::npos) << status.json;
        EXPECT_NE(status.json.find("\"jobs\":{\"limit\":2,\"running\":0,\"free\":2}"), std::string::npos) << status.json;
        EXPECT_NE(status.json.find("\"services\":[{\"name\":\"strata\",\"port\":" + server.Text() + ",\"state\":\"up\",\"needs\":[\"gpu\"],\"slots\":{\"gpu\":0},"
                                   "\"job\":\"" + launch.id + "\",\"label\":\"strata launch\",\"stop\":false,"),
            std::string::npos)
            << status.json;
        EXPECT_NE(status.text.find("Service strata on port " + server.Text() + ": up"), std::string::npos) << status.text;
        // GENCAPS says the same, so --peer auto sees the GPU taken.
        Fields caps;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) { channel.WriteFrame({"GENCAPS"}) && channel.ReadFrame(caps); }));
        EXPECT_NE(ParseGenCapsReply(caps).value_or("").find(GpuTaken), std::string::npos);
        // Its figures have no free GPU slot.
        ASSERT_EVENTUALLY([&] { return OwnGpuSlots(pair.b) == 0; });

        // A GPU job waits for it; a CPU job beside it runs; a GPU job that cannot wait is refused.
        const GenStartOutcome train = StartJob(pair.a, pair.b, "train", "{}", {}, {"gpu"});
        const GenStartOutcome plain = StartJob(pair.a, pair.b, "plain", "{}", {}, {"cpu"});
        ASSERT_TRUE(train.ok && plain.ok);
        // Taken in: in line there now, so never sent anywhere else.
        EXPECT_TRUE(train.sent && plain.sent);
        ASSERT_TRUE(WaitForState(pair.a, pair.b, plain.id, "done"));
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, train.id), "queued");
        GenOutcome attached;
        ASSERT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
            pair.a.home.MakeFolder("out");
            attached = GenJob(channel).Run({"render", "{}", 0, {"gpu"}}, {}, pair.a.home / "out", {});
        }));
        EXPECT_FALSE(attached.done);
        EXPECT_EQ(attached.error, "Busy with another job.");
        EXPECT_FALSE(attached.sent);

        // The server stops: after the grace the service is gone, and the GPU job runs.
        server.Close();
        ASSERT_TRUE(WaitForState(pair.a, pair.b, train.id, "done"));
        EXPECT_FALSE(Lists(pair, "strata"));
        EXPECT_TRUE(Lists(pair, GpuFree));
        EXPECT_EQ(Contents(pair.b.home / "jobs/services.jsonl"), "");
        ASSERT_EVENTUALLY([&] { return OwnGpuSlots(pair.b) == 1; });
    }

    TEST(Service, AServiceThatNeverAnswersIsDroppedAndItsSlotsFreed)
    {
        // A port nothing listens on.
        Port gone;
        gone.Close();
        PairedPair pair(ServiceHost(1.5));
        ASSERT_TRUE(pair.Pair());
        const GenStartOutcome launch = StartJob(pair.a, pair.b, "launch", "{\"service\":\"never " + gone.Text() + " needs=gpu\"}");
        ASSERT_TRUE(launch.ok) << launch.error;
        ASSERT_TRUE(WaitForState(pair.a, pair.b, launch.id, "done"));
        // Starting: it holds the GPU while it may still come up.
        const std::string starting = StatusJson(pair);
        EXPECT_NE(starting.find("\"name\":\"never\",\"port\":" + gone.Text() + ",\"state\":\"starting\""), std::string::npos) << starting;
        EXPECT_NE(starting.find(GpuTaken), std::string::npos) << starting;
        ASSERT_EVENTUALLY([&] { return !Lists(pair, "never"); });
        EXPECT_TRUE(Lists(pair, GpuFree));
    }

    TEST(Service, ServicesOutliveGibsonAndTheirPortsAreTriedAgainWhenItStarts)
    {
        Port server;
        PairedPair pair(ServiceHost());
        ASSERT_TRUE(pair.Pair());
        const GenStartOutcome launch = StartJob(pair.a, pair.b, "launch", "{\"service\":\"strata " + server.Text() + " needs=gpu stop=true\"}");
        ASSERT_TRUE(launch.ok) << launch.error;
        ASSERT_TRUE(WaitForState(pair.a, pair.b, launch.id, "done"));
        ASSERT_EVENTUALLY([&] { return Lists(pair, "\"state\":\"up\""); });

        // Gibson goes away and comes back; the server ran on.
        pair.b.service.reset();
        ASSERT_TRUE(pair.b.Restart());
        const std::string again = StatusJson(pair);
        EXPECT_NE(again.find("\"name\":\"strata\",\"port\":" + server.Text()), std::string::npos) << again;
        EXPECT_NE(again.find(GpuTaken), std::string::npos) << again;
        EXPECT_NE(again.find("\"stop\":true"), std::string::npos) << again;
        ASSERT_EVENTUALLY([&] { return Lists(pair, "\"state\":\"up\""); });
        // A GPU job still waits for it.
        const GenStartOutcome train = StartJob(pair.a, pair.b, "train", "{}", {}, {"gpu"});
        ASSERT_TRUE(train.ok);
        TestSupport::RunUntil([] { return false; }, 500);
        EXPECT_EQ(StateIn(ListJobs(pair.a, pair.b).json, train.id), "queued");

        // Away again, and the server stops meanwhile: it is let go once Gibson is back.
        pair.b.service.reset();
        server.Close();
        ASSERT_TRUE(pair.b.Restart());
        ASSERT_TRUE(WaitForState(pair.a, pair.b, train.id, "done"));
        EXPECT_FALSE(Lists(pair, "strata"));
    }

    TEST(Service, StopServiceRunsItsStopCommandThere)
    {
        Port server;
        PairedPair pair(ServiceHost());
        ASSERT_TRUE(pair.Pair());
        const std::string stopped = pair.b.home / "stopped";
        // An attached job declares it as a detached one does, and the caller sees the line too.
        const JobResult first = RunJob(pair, "{\"service\":\"llm " + server.Text() + " stop=touch " + stopped + "; echo bye; exit 4\"}");
        ASSERT_TRUE(first.outcome.done) << first.outcome.error;
        EXPECT_NE(std::find(first.log.begin(), first.log.end(), "SERVICE llm " + server.Text() + " stop=touch " + stopped + "; echo bye; exit 4"),
            first.log.end());
        ASSERT_EVENTUALLY([&] { return Lists(pair, "\"name\":\"llm\""); });
        // It names nothing it needs, so it holds nothing (not the default cpu a job would).
        ASSERT_EVENTUALLY([&] { return Lists(pair, "\"name\":\"llm\",\"port\":" + server.Text() + ",\"state\":\"up\",\"needs\":[],\"slots\":{}"); });

        std::string output;
        std::string error;
        EXPECT_EQ(StopService(pair, "llm", output, error), 4) << error;
        EXPECT_EQ(output, "bye");
        EXPECT_TRUE(g_file_test(stopped.c_str(), G_FILE_TEST_EXISTS));
        // It stays listed until its port stops answering.
        EXPECT_TRUE(Lists(pair, "\"name\":\"llm\""));

        // Declared again: it replaces the one before (one llm, the new stop command).
        const JobResult second = RunJob(pair, "{\"service\":\"llm " + server.Text() + " stop=echo second\"}");
        ASSERT_TRUE(second.outcome.done) << second.outcome.error;
        ASSERT_EVENTUALLY([&] {
            std::string said;
            std::string why;
            return StopService(pair, "llm", said, why) == 0 && said == "second";
        });
        const std::string json = StatusJson(pair);
        EXPECT_EQ(json.find("\"name\":\"llm\""), json.rfind("\"name\":\"llm\"")) << json;

        // One declared without a stop command, and one never declared, say so.
        ASSERT_TRUE(RunJob(pair, "{\"service\":\"plain " + server.Text() + "\"}").outcome.done);
        ASSERT_EVENTUALLY([&] { return Lists(pair, "\"name\":\"plain\""); });
        EXPECT_FALSE(StopService(pair, "plain", output, error));
        EXPECT_EQ(error, "Service plain was declared without a stop command (stop=...), so it cannot be stopped from here.");
        EXPECT_FALSE(StopService(pair, "nothing", output, error));
        EXPECT_EQ(error, "That computer keeps no service called nothing (gibson-gen status lists them).");
    }
}
