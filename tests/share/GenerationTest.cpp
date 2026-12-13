#include "Generation.h"

#include "Names.h"
#include "Peer.h"
#include "RemoteExec.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <sys/xattr.h>
#include <unistd.h>

#include <string>

namespace Gibson
{
    namespace
    {
        std::string Contents(const std::string& path)
        {
            g_autofree char* text = nullptr;
            return g_file_get_contents(path.c_str(), &text, nullptr, nullptr) ? text : "";
        }
    }

    TEST(Generation, AJobsOutputNeverReplacesTheUsersOwnFile)
    {
        TestSupport::TempDir out;
        out.MakeFile("Makefile", "mine");
        out.MakeFile("a.partial", "theirs");
        std::string name;
        ASSERT_TRUE(KeepGenOutput(out / "a.partial", out.Path(), "Makefile", "abc", name));
        EXPECT_EQ(name, "Makefile (2)");
        EXPECT_EQ(Contents(out / "Makefile"), "mine");
        EXPECT_EQ(Contents(out / "Makefile (2)"), "theirs");
        EXPECT_FALSE(g_file_test((out / "a.partial").c_str(), G_FILE_TEST_EXISTS));
        if (getxattr((out / "Makefile (2)").c_str(), FromAttribute, nullptr, 0) < 0)
        {
            GTEST_SKIP() << "no user extended attributes here, so the mark cannot be checked";
        }
        // The next run's output replaces the one a job brought, and still not the user's.
        out.MakeFile("b.partial", "theirs again");
        ASSERT_TRUE(KeepGenOutput(out / "b.partial", out.Path(), "Makefile", "abc", name));
        EXPECT_EQ(name, "Makefile (2)");
        EXPECT_EQ(Contents(out / "Makefile"), "mine");
        EXPECT_EQ(Contents(out / "Makefile (2)"), "theirs again");
        // A fresh name is taken as it is.
        out.MakeFile("c.partial", "new");
        ASSERT_TRUE(KeepGenOutput(out / "c.partial", out.Path(), "result.json", "abc", name));
        EXPECT_EQ(name, "result.json");
    }

    TEST(Generation, ARequestSurvivesTheWireWithNewlinesInTheSpec)
    {
        GenRequest request;
        request.label = "fire wall";
        request.spec = "{\n  \"id\": \"fire-wall-clip\"\n}";
        request.inputs = 2;
        const Fields fields = EncodeGenRequest(request);
        ASSERT_EQ(fields.size(), 4u);
        EXPECT_EQ(fields[0], "GEN");
        for (const std::string& field : fields)
        {
            EXPECT_EQ(field.find('\n'), std::string::npos);
        }
        std::string error;
        const std::optional<GenRequest> parsed = ParseGenRequest(fields, error);
        ASSERT_TRUE(parsed) << error;
        EXPECT_EQ(parsed->label, "fire wall");
        EXPECT_EQ(parsed->spec, request.spec);
        EXPECT_EQ(parsed->inputs, 2);
    }

    TEST(Generation, RequestsPastTheLimitsAreRefusedWithAReason)
    {
        std::string error;
        GenRequest big;
        big.spec = std::string(MaxGenSpecBytes + 1, 'x');
        EXPECT_FALSE(ParseGenRequest(EncodeGenRequest(big), error));
        EXPECT_EQ(error, "The spec is too big.");

        GenRequest many;
        many.spec = "{}";
        many.inputs = MaxGenFiles + 1;
        EXPECT_FALSE(ParseGenRequest(EncodeGenRequest(many), error));
        EXPECT_EQ(error, "Too many input files.");

        GenRequest empty;
        EXPECT_FALSE(ParseGenRequest(EncodeGenRequest(empty), error));
        EXPECT_FALSE(ParseGenRequest({"GEN", "zz", HexEncode("{}"), "0"}, error));
        EXPECT_FALSE(ParseGenRequest({"GEN", "", HexEncode("{}"), "-1"}, error));
        EXPECT_FALSE(ParseGenRequest({"GEN", "", HexEncode("{}")}, error));
        EXPECT_EQ(error, "bad request");
    }

    TEST(Generation, TheBiggestSpecStillFitsInAFrame)
    {
        GenRequest request;
        request.label = std::string(MaxGenLabelBytes, 'l');
        request.spec = std::string(MaxGenSpecBytes, 's');
        request.inputs = MaxGenFiles;
        EXPECT_LE(EncodeFrame(EncodeGenRequest(request)).size() - 4, MaxFrameBytes);
        EXPECT_LE(EncodeFrame(EncodeGenCapsReply(std::string(MaxGenCapsBytes, 'c'))).size() - 4, MaxFrameBytes);
    }

    TEST(Generation, TheLabelIsMadeSafeToShow)
    {
        GenRequest request;
        request.label = "evil\x1b[31m\nlabel";
        request.spec = "{}";
        std::string error;
        const std::optional<GenRequest> parsed = ParseGenRequest(EncodeGenRequest(request), error);
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->label, "evil[31mlabel");
    }

    TEST(Generation, NamesAreOnePlainFileName)
    {
        EXPECT_TRUE(ValidGenName("fire-wall-key.png"));
        EXPECT_TRUE(ValidGenName("result.json"));
        EXPECT_TRUE(ValidGenName(std::string(255, 'a')));
        EXPECT_FALSE(ValidGenName(std::string(256, 'a')));
        EXPECT_FALSE(ValidGenName(""));
        EXPECT_FALSE(ValidGenName("."));
        EXPECT_FALSE(ValidGenName(".."));
        EXPECT_FALSE(ValidGenName("../x"));
        EXPECT_FALSE(ValidGenName("a/b"));
        EXPECT_FALSE(ValidGenName(".hidden"));
        EXPECT_FALSE(ValidGenName(std::string("a\0b", 3)));
        EXPECT_FALSE(ValidGenName("line\nbreak"));
    }

    TEST(Generation, EveryFrameOfTheStreamRoundTrips)
    {
        GenFrame file;
        file.kind = GenFrame::Kind::File;
        file.text = "clip.mp4";
        file.size = 12345;
        std::optional<GenFrame> back = ParseGenFrame(EncodeGenFrame(file));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::File);
        EXPECT_EQ(back->text, "clip.mp4");
        EXPECT_EQ(back->size, 12345u);

        GenFrame log;
        log.kind = GenFrame::Kind::Log;
        log.text = "PROGRESS 0.5 sampling step 10/20";
        back = ParseGenFrame(EncodeGenFrame(log));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Log);
        EXPECT_EQ(back->text, log.text);

        GenFrame done;
        done.kind = GenFrame::Kind::Done;
        done.exitCode = 3;
        back = ParseGenFrame(EncodeGenFrame(done));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Done);
        EXPECT_EQ(back->exitCode, 3);

        GenFrame fail;
        fail.kind = GenFrame::Kind::Fail;
        fail.text = "Cancelled.";
        back = ParseGenFrame(EncodeGenFrame(fail));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Fail);
        EXPECT_EQ(back->text, "Cancelled.");

        GenFrame cancel;
        cancel.kind = GenFrame::Kind::Cancel;
        EXPECT_EQ(EncodeGenFrame(cancel), (Fields{"CANCEL"}));
        back = ParseGenFrame({"CANCEL"});
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Cancel);
    }

    TEST(Generation, TheWireFormatIsWhatTheContractSays)
    {
        GenFrame file;
        file.kind = GenFrame::Kind::File;
        file.text = "a.png";
        file.size = 7;
        EXPECT_EQ(EncodeGenFrame(file), (Fields{"FILE", HexEncode("a.png"), "7"}));
        GenFrame log;
        log.kind = GenFrame::Kind::Log;
        log.text = "hi there";
        EXPECT_EQ(EncodeGenFrame(log), (Fields{"LOG", HexEncode("hi there")}));
        GenFrame done;
        done.kind = GenFrame::Kind::Done;
        EXPECT_EQ(EncodeGenFrame(done), (Fields{"DONE", "0"}));
        GenFrame fail;
        fail.kind = GenFrame::Kind::Fail;
        fail.text = "why";
        EXPECT_EQ(EncodeGenFrame(fail), (Fields{"FAIL", HexEncode("why")}));
        EXPECT_EQ(EncodeGenCapsReply("{}"), (Fields{"OK", HexEncode("{}")}));
        EXPECT_EQ(ParseGenCapsReply({"OK", HexEncode("{\"worker\":\"x\"}")}), std::string("{\"worker\":\"x\"}"));
        EXPECT_FALSE(ParseGenCapsReply({"ERR", "No generator is set up on that computer."}));
    }

    TEST(Generation, BadFramesAreRefused)
    {
        EXPECT_FALSE(ParseGenFrame({}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("../escape"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("a/../b"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("/etc/passwd"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("a//b"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("a/"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("a/.hidden"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode(""), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("ok.png"), "-1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("ok.png"), std::to_string(MaxGenFileBytes + 1)}));
        // An input past the outputs' total (a model's weights) is still one frame.
        const std::optional<GenFrame> big = ParseGenFrame({"FILE", HexEncode("weights.pt2"), std::to_string(MaxGenOutputBytes + 1)});
        ASSERT_TRUE(big);
        EXPECT_EQ(big->size, MaxGenOutputBytes + 1);
        static_assert(MaxGenInputBytes >= 32ull << 30, "inputs take a large model's weights");
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("ok.png")}));
        EXPECT_FALSE(ParseGenFrame({"DONE", "256"}));
        EXPECT_FALSE(ParseGenFrame({"DONE", "x"}));
        EXPECT_FALSE(ParseGenFrame({"LOG", "not hex"}));
        EXPECT_FALSE(ParseGenFrame({"LOG", HexEncode(std::string(MaxGenLogLineBytes + 1, 'x'))}));
        EXPECT_FALSE(ParseGenFrame({"CANCEL", "now"}));
        EXPECT_FALSE(ParseGenFrame({"EXIT", "0"}));
    }

    TEST(Generation, LogLinesAreMadeSafeToShow)
    {
        const std::optional<GenFrame> frame = ParseGenFrame({"LOG", HexEncode("\x1b]0;title\x07red")});
        ASSERT_TRUE(frame);
        EXPECT_EQ(frame->text, "]0;titlered");
    }

    TEST(Generation, TheWorkerRunsInTheUsersShellWithItsOwnOutputOnly)
    {
        const std::string script = GenWorkerScript("tm worker", "run", "/home/me/.cache/gibson/gen/ab'c");
        EXPECT_EQ(script, "{ tm worker run '/home/me/.cache/gibson/gen/ab'\\''c'\n} 1>&3 2>&4 3>&- 4>&-\n");
        EXPECT_EQ(GenWorkerScript("tm worker", "caps", ""), "{ tm worker caps\n} 1>&3 2>&4 3>&- 4>&-\n");
        EXPECT_EQ(GenWorkerArgv("/bin/bash", script), (std::vector<std::string>{"/bin/bash", "-lic", script}));
    }

    TEST(Generation, OutputIsCutIntoLines)
    {
        LineSplitter splitter;
        std::vector<std::string> lines;
        auto take = [&](std::string line) { lines.push_back(std::move(line)); };
        splitter.Feed("PROGRESS 0.1 lo", take);
        splitter.Feed("ading\nframe=1\rframe=2\r\n\n", take);
        splitter.Feed("tail", take);
        EXPECT_EQ(lines, (std::vector<std::string>{"PROGRESS 0.1 loading", "frame=1", "frame=2"}));
        splitter.Flush(take);
        EXPECT_EQ(lines.back(), "tail");

        lines.clear();
        splitter.Feed(std::string(MaxGenLogLineBytes + 10, 'x'), take);
        splitter.Flush(take);
        ASSERT_EQ(lines.size(), 2u);
        EXPECT_EQ(lines[0].size(), MaxGenLogLineBytes);
        EXPECT_EQ(lines[1].size(), 10u);
    }

    TEST(Generation, AnOutputMayBeAPathUnderOut)
    {
        GenFrame file;
        file.kind = GenFrame::Kind::File;
        file.text = "fits/run1/fit.json";
        file.size = 3;
        const std::optional<GenFrame> back = ParseGenFrame(EncodeGenFrame(file));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->text, "fits/run1/fit.json");
        EXPECT_TRUE(ValidGenOutputName("a/b/c/d/e/f/g/h"));
        EXPECT_FALSE(ValidGenOutputName("a/b/c/d/e/f/g/h/i"));
        const std::string part(200, 'x');
        EXPECT_TRUE(ValidGenOutputName(part + "/" + part));
        EXPECT_FALSE(ValidGenOutputName(part + "/" + part + "/" + part + "/" + part + "/" + part + "/" + part));
        // An input is still one plain name.
        EXPECT_FALSE(ValidGenName("fits/fit.json"));
    }

    TEST(Generation, OnlyPlainFilesWithGoodNamesGoBack)
    {
        TestSupport::TempDir out;
        out.MakeFile("result.json", "{}");
        out.MakeFile("clip.mp4", "12345");
        out.MakeFile(".partial", "x");
        out.MakeFolder("nested");
        out.MakeFile("nested/deep.png", "x");
        out.MakeFolder(".cache");
        out.MakeFile(".cache/skip", "x");
        ASSERT_EQ(symlink("/etc/passwd", (out / "passwd").c_str()), 0);
        // A link to a folder is not followed.
        ASSERT_EQ(symlink("/etc", (out / "etc").c_str()), 0);
        std::vector<GenOutput> outputs;
        std::string error;
        ASSERT_TRUE(ListGenOutputs(out.Path(), outputs, error)) << error;
        ASSERT_EQ(outputs.size(), 3u);
        EXPECT_EQ(outputs[0].name, "clip.mp4");
        EXPECT_EQ(outputs[0].size, 5u);
        EXPECT_EQ(outputs[1].name, "nested/deep.png");
        EXPECT_EQ(outputs[2].name, "result.json");

        // A folder that is not there has nothing in it.
        EXPECT_TRUE(ListGenOutputs(out / "missing", outputs, error));
        EXPECT_TRUE(outputs.empty());
    }

    TEST(Generation, TooManyOutputsAreRefused)
    {
        TestSupport::TempDir out;
        for (int i = 0; i <= MaxGenFiles; ++i)
        {
            out.MakeFile("f" + std::to_string(i), "");
        }
        std::vector<GenOutput> outputs;
        std::string error;
        EXPECT_FALSE(ListGenOutputs(out.Path(), outputs, error));
        EXPECT_FALSE(error.empty());
    }

    TEST(Generation, ATreeIsRemovedWithoutFollowingLinks)
    {
        TestSupport::TempDir dir;
        dir.MakeFolder("keep");
        dir.MakeFile("keep/precious.txt", "x");
        dir.MakeFolder("job/out/deeper");
        dir.MakeFile("job/out/deeper/a.png", "x");
        ASSERT_EQ(symlink((dir / "keep").c_str(), (dir / "job/link").c_str()), 0);
        RemoveTree(dir / "job");
        EXPECT_FALSE(g_file_test((dir / "job").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(g_file_test((dir / "keep/precious.txt").c_str(), G_FILE_TEST_IS_REGULAR));
    }

    TEST(GenProgress, ReadsTheWorkersProgressLines)
    {
        const auto half = ParseGenProgressLine("PROGRESS 0.5 step 30000/60000");
        ASSERT_TRUE(half);
        EXPECT_FLOAT_EQ(half->fraction, 0.5f);
        EXPECT_EQ(half->message, "step 30000/60000");
        const auto bare = ParseGenProgressLine("PROGRESS 1");
        ASSERT_TRUE(bare);
        EXPECT_FLOAT_EQ(bare->fraction, 1.0f);
        EXPECT_EQ(bare->message, "");
        EXPECT_FLOAT_EQ(ParseGenProgressLine("PROGRESS 7 over")->fraction, 1.0f);
        EXPECT_FLOAT_EQ(ParseGenProgressLine("PROGRESS -2 under")->fraction, 0.0f);
        EXPECT_EQ(ParseGenProgressLine("PROGRESS 0.2 \x1b[31mred")->message, "[31mred");
        EXPECT_FALSE(ParseGenProgressLine("PROGRESS half done"));
        EXPECT_FALSE(ParseGenProgressLine("PROGRESS nan"));
        EXPECT_FALSE(ParseGenProgressLine("PROGRESS "));
        EXPECT_FALSE(ParseGenProgressLine("step 3 PROGRESS 0.5"));
        EXPECT_FALSE(ParseGenProgressLine("progress 0.5"));
    }

    TEST(GenProgress, TheJobStateKeepsTheLatestProgressAndTheLastLines)
    {
        GenJobState state;
        EXPECT_FALSE(state.Line("before any job"));
        state.Start("ab12", "lifter", 100);
        EXPECT_FALSE(state.Line("loading"));
        EXPECT_TRUE(state.Line("PROGRESS 0.25 a quarter"));
        for (int i = 0; i < 30; ++i)
        {
            state.Line("line " + std::to_string(i));
        }
        GenJobSnapshot job = state.Snapshot();
        EXPECT_TRUE(job.running);
        EXPECT_EQ(job.peer, "ab12");
        EXPECT_EQ(job.label, "lifter");
        EXPECT_FLOAT_EQ(job.progress, 0.25f);
        EXPECT_EQ(job.message, "a quarter");
        ASSERT_EQ(job.lines.size(), MaxGenStatusLines);
        EXPECT_EQ(job.lines.front(), "line 10");
        EXPECT_EQ(job.lines.back(), "line 29");

        state.End("exit 0", 160);
        job = state.Snapshot();
        EXPECT_FALSE(job.running);
        EXPECT_EQ(job.lastLabel, "lifter");
        EXPECT_EQ(job.lastOutcome, "exit 0");
        // An early failure after that (no job had started) leaves the last one alone.
        state.End("connection lost", 170);
        EXPECT_EQ(state.Snapshot().lastOutcome, "exit 0");
        // A new job starts with no progress and no lines.
        state.Start("cd34", "next", 200);
        job = state.Snapshot();
        EXPECT_LT(job.progress, 0);
        EXPECT_TRUE(job.lines.empty());
    }

    TEST(GenProgress, StatusSaysWhatTheJobIsDoing)
    {
        GenJobState state;
        state.Start("ab12", "lifter", 1000);
        state.Line("PROGRESS 0.25 step 15000/60000");
        state.Line("held-out pos 0.19");
        const GenJobSnapshot job = state.Snapshot();
        EXPECT_EQ(GenStatusJson(job, "laptop", 1600),
            "{\"running\":true,\"label\":\"lifter\",\"for\":\"laptop\",\"elapsed\":600,\"progress\":0.25,"
            "\"message\":\"step 15000/60000\",\"remaining\":1800,\"lines\":[\"held-out pos 0.19\"]}");
        EXPECT_EQ(GenStatusText(job, "laptop", 1600), "lifter for laptop: 25% · step 15000/60000 · running 10m, about 30m left\n  held-out pos 0.19");
        state.End("exit 0", 2000);
        EXPECT_EQ(GenStatusJson(state.Snapshot(), "", 2090),
            "{\"running\":false,\"last\":{\"label\":\"lifter\",\"outcome\":\"exit 0\",\"ago\":90}}");
        EXPECT_EQ(GenStatusText(state.Snapshot(), "", 2090), "Idle (last: lifter, exit 0, 1m ago)");
        EXPECT_EQ(GenStatusText(GenJobState{}.Snapshot(), "", 0), "Idle");
        // No PROGRESS yet: no percentage and no estimate.
        GenJobState quiet;
        quiet.Start("ab12", "render", 0);
        EXPECT_EQ(GenStatusText(quiet.Snapshot(), "studio", 45), "render for studio: running 45s");
        EXPECT_NE(GenStatusJson(quiet.Snapshot(), "studio", 45).find("\"progress\":null"), std::string::npos);
    }

    TEST(GenProgress, StatusRepliesAndJobFramesSurviveTheWire)
    {
        const Fields reply = EncodeGenStatusReply({"{\"running\":false}", "Idle\nnext \x1b[2Jline"});
        const auto status = ParseGenStatusReply(reply);
        ASSERT_TRUE(status);
        EXPECT_EQ(status->json, "{\"running\":false}");
        EXPECT_EQ(status->text, "Idle\nnext [2Jline");
        EXPECT_FALSE(ParseGenStatusReply({"OK", HexEncode("{}")}));
        EXPECT_FALSE(ParseGenStatusReply({"ERR", "Generating is off on that computer."}));

        PeerGenJob job;
        job.running = true;
        job.label = "lifter-v3";
        job.progress = 0.4216f;
        job.message = "step 25296/60000";
        job.elapsed = 754.9;
        job.worker = "tm";
        job.queued = 2;
        // The first eight fields as older Gibsons read them; then the limit (0: not said) and no jobs beside it;
        // then whether each job holds a GPU slot, and how many GPU slots there are.
        EXPECT_EQ(EncodeGenJob(job),
            (Fields{"GENJOB", "1", HexEncode("lifter-v3"), "422", HexEncode("step 25296/60000"), "754", HexEncode("tm"), "2", "0", "0", "0", "0"}));
        const auto back = ParseGenJob(EncodeGenJob(job));
        ASSERT_TRUE(back);
        EXPECT_TRUE(back->running);
        EXPECT_EQ(back->label, "lifter-v3");
        EXPECT_FLOAT_EQ(back->progress, 0.422f);
        EXPECT_EQ(back->message, "step 25296/60000");
        EXPECT_DOUBLE_EQ(back->elapsed, 754);
        EXPECT_EQ(back->worker, "tm");
        EXPECT_EQ(back->queued, 2);
        // From an older Gibson: six fields, no worker, no queue. Fields past the known ones are ignored.
        const auto old = ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "0"});
        ASSERT_TRUE(old);
        EXPECT_TRUE(old->worker.empty());
        EXPECT_EQ(old->queued, 0);
        EXPECT_EQ(ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "0", "", "-1"})->queued, 0);
        EXPECT_TRUE(ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "0", HexEncode("run"), "later"}));
        EXPECT_TRUE(ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "0", HexEncode("../bad")})->worker.empty());
        EXPECT_TRUE(ParseGenStatusReply({"OK", HexEncode("{}"), HexEncode("Idle"), "later"}));
        const auto idle = ParseGenJob(EncodeGenJob({}));
        ASSERT_TRUE(idle);
        EXPECT_FALSE(idle->running);
        EXPECT_LT(idle->progress, 0);
        EXPECT_FALSE(ParseGenJob({"GENJOB", "1", HexEncode("x"), "1001", "", "0"}));
        EXPECT_FALSE(ParseGenJob({"GENJOB", "2", HexEncode("x"), "5", "", "0"}));
        EXPECT_FALSE(ParseGenJob({"GENJOB", "1", "zz", "5", "", "0"}));
        EXPECT_FALSE(ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "-3"}));
        EXPECT_FALSE(ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", ""}));
    }

    TEST(GenWorkers, WhichJobsHoldTheGpuGoAfterWhatOlderGibsonsRead)
    {
        PeerGenJob first;
        first.running = true;
        first.label = "handles";
        first.limit = 3;
        first.gpuSlots = 1;
        PeerGenJob beside = first;
        beside.label = "hair";
        beside.gpu = true;
        const Fields frame = EncodeGenJob(first, {beside});
        ASSERT_EQ(frame.size(), 17u);
        EXPECT_EQ(frame[15], "01");
        EXPECT_EQ(frame[16], "1");
        std::vector<PeerGenJob> others;
        const auto back = ParseGenJob(frame, &others);
        ASSERT_TRUE(back);
        EXPECT_FALSE(back->gpu);
        EXPECT_EQ(back->gpuSlots, 1);
        ASSERT_EQ(others.size(), 1u);
        EXPECT_TRUE(others[0].gpu);
        // From an older Gibson (no tail), or a tail that does not fit: no GPU said.
        Fields old(frame.begin(), frame.end() - 2);
        const auto older = ParseGenJob(old, &others);
        ASSERT_TRUE(older);
        EXPECT_EQ(older->gpuSlots, 0);
        EXPECT_FALSE(others[0].gpu);
        Fields bad = frame;
        bad[15] = "1";
        bad[16] = "-2";
        const auto spoiled = ParseGenJob(bad, &others);
        ASSERT_TRUE(spoiled);
        EXPECT_FALSE(spoiled->gpu);
        EXPECT_EQ(spoiled->gpuSlots, 0);
        EXPECT_FALSE(others[0].gpu);
        // An idle computer still says how many GPU slots it has.
        PeerGenJob idle;
        idle.gpuSlots = 2;
        EXPECT_EQ(ParseGenJob(EncodeGenJob(idle))->gpuSlots, 2);
    }

    TEST(GenWorkers, WaitingJobsAndTheirIdsFollowTheGpuFields)
    {
        PeerGenJob first;
        first.running = true;
        first.label = "handles";
        first.id = "abcdef1234";
        first.limit = 2;
        PeerGenJob beside;
        beside.running = true;
        beside.label = "hair";
        beside.gpu = true;
        PeerQueuedJob gpu;
        gpu.label = "train";
        gpu.id = "bbbbbbbb";
        gpu.gpu = true;
        PeerQueuedJob update;
        update.label = "Updating Gibson";
        update.id = "cccccccc";
        update.core = true;
        PeerQueuedJob bake;
        bake.label = "bake";
        bake.id = "dddddddd";
        first.line = {gpu, update, bake};
        first.queued = 3;
        const Fields frame = EncodeGenJob(first, {beside});
        const auto queue = std::find(frame.begin(), frame.end(), "Q");
        ASSERT_NE(queue, frame.end());
        std::vector<PeerGenJob> others;
        const auto back = ParseGenJob(frame, &others);
        ASSERT_TRUE(back);
        EXPECT_EQ(back->id, "abcdef1234");
        ASSERT_EQ(others.size(), 1u);
        EXPECT_TRUE(others[0].id.empty());
        ASSERT_EQ(back->line.size(), 3u);
        EXPECT_EQ(back->line[0].label, "train");
        EXPECT_TRUE(back->line[0].gpu);
        EXPECT_FALSE(back->line[0].core);
        EXPECT_EQ(back->line[1].id, "cccccccc");
        EXPECT_TRUE(back->line[1].core);
        EXPECT_FALSE(back->line[1].gpu);
        EXPECT_EQ(back->line[2].label, "bake");
        EXPECT_FALSE(back->line[2].gpu);
        EXPECT_FALSE(back->line[2].core);
        // A frame with no Q still has no line.
        Fields older(frame.begin(), queue);
        const auto plain = ParseGenJob(older, &others);
        ASSERT_TRUE(plain);
        EXPECT_TRUE(plain->line.empty());
        EXPECT_TRUE(plain->id.empty());
    }

    TEST(GenWorkers, TheWorkerLineNamesTheWorkerAndIsNotKeptAsALogLine)
    {
        EXPECT_EQ(ParseGenWorkerLine("WORKER tm"), "tm");
        EXPECT_EQ(ParseGenWorkerLine("WORKER moddern-2.1 "), "moddern-2.1");
        EXPECT_FALSE(ParseGenWorkerLine("WORKER ../x"));
        EXPECT_FALSE(ParseGenWorkerLine("WORKER "));
        EXPECT_FALSE(ParseGenWorkerLine("worker tm"));
        EXPECT_FALSE(ParseGenWorkerLine("WORKER .hidden"));

        GenJobState state;
        state.Start("ab12", "lifter", 0);
        EXPECT_FALSE(state.Line("WORKER tm"));
        state.Line("loading");
        GenJobSnapshot job = state.Snapshot();
        EXPECT_EQ(job.worker, "tm");
        EXPECT_EQ(job.lines, std::vector<std::string>{"loading"});
        state.Start("ab12", "next", 10);
        EXPECT_TRUE(state.Snapshot().worker.empty());
    }

    TEST(GenWorkers, OnlyARunningJobCanBeAskedToStop)
    {
        GenJobState state;
        EXPECT_FALSE(state.RequestStop());
        EXPECT_FALSE(state.StopRequested());
        state.Start("ab12", "lifter", 0);
        EXPECT_TRUE(state.RequestStop());
        EXPECT_TRUE(state.StopRequested());
        state.End("Stopped", 5);
        state.Start("ab12", "next", 10);
        EXPECT_FALSE(state.StopRequested());
    }

    TEST(GenWorkers, TheWorkerListIsReadLineByLine)
    {
        const auto workers = ParseGenWorkerList("tm\t1\t\timage,video\nmoddern\t0\tmodel missing\t\n\nbad name\t1\nrun\t1\t\trun\ntm\t0\tagain\n");
        ASSERT_EQ(workers.size(), 3u);
        EXPECT_EQ(workers[0], (PeerWorker{"tm", true, "", "image,video"}));
        EXPECT_EQ(workers[1], (PeerWorker{"moddern", false, "model missing", ""}));
        EXPECT_EQ(workers[2].name, "run");
        // Two fields are enough; at most MaxGenWorkers are kept.
        EXPECT_EQ(ParseGenWorkerList("solo\t1"), (std::vector<PeerWorker>{{"solo", true, "", ""}}));
        std::string many;
        for (size_t i = 0; i < MaxGenWorkers + 5; ++i)
        {
            many += "w" + std::to_string(i) + "\t1\n";
        }
        EXPECT_EQ(ParseGenWorkerList(many).size(), MaxGenWorkers);
    }

    TEST(GenWorkers, TheWorkersFrameSurvivesTheWire)
    {
        const std::vector<PeerWorker> workers{{"tm", true, "", "image,video"}, {"moddern", false, "model missing", ""}};
        const Fields frame = EncodeGenWorkers(workers);
        EXPECT_EQ(frame[0], "WORKERS");
        EXPECT_EQ(frame[1], "2");
        EXPECT_EQ(ParseGenWorkers(frame), workers);
        EXPECT_EQ(ParseGenWorkers({"WORKERS", "0"}), std::vector<PeerWorker>{});
        EXPECT_FALSE(ParseGenWorkers({"WORKERS", "1", HexEncode("tm"), "1", ""}));
        EXPECT_FALSE(ParseGenWorkers({"WORKERS", "1", HexEncode("a b"), "1", "", ""}));
        EXPECT_FALSE(ParseGenWorkers({"WORKERS", "1", HexEncode("tm"), "2", "", ""}));
        EXPECT_FALSE(ParseGenWorkers({"WORKERS", "99"}));
        Fields later = frame;
        later.push_back("later");
        EXPECT_EQ(ParseGenWorkers(later), workers);
    }

    TEST(GenJobs, AStartRequestIsAGenRequestUnderAnotherVerb)
    {
        GenRequest request{"lifter", "{\"worker\":\"run\"}", 2};
        const Fields fields = EncodeGenStartRequest(request);
        EXPECT_EQ(fields[0], "GENSTART");
        std::string error;
        const auto parsed = ParseGenStartRequest(fields, error);
        ASSERT_TRUE(parsed) << error;
        EXPECT_EQ(parsed->label, "lifter");
        EXPECT_EQ(parsed->spec, request.spec);
        EXPECT_EQ(parsed->inputs, 2);
        // Each verb reads only its own.
        EXPECT_FALSE(ParseGenRequest(fields, error));
        EXPECT_FALSE(ParseGenStartRequest(EncodeGenRequest(request), error));
        GenRequest big{"x", std::string(MaxGenSpecBytes + 1, 'x'), 0};
        EXPECT_FALSE(ParseGenStartRequest(EncodeGenStartRequest(big), error));
        EXPECT_EQ(error, "The spec is too big.");
    }

    TEST(GenJobs, IdsArePlainAndNewOnesAreValid)
    {
        EXPECT_TRUE(ValidGenJobId("k3x9a0b2c4d1"));
        EXPECT_FALSE(ValidGenJobId("short"));
        EXPECT_FALSE(ValidGenJobId("../../etc/passwd"));
        EXPECT_FALSE(ValidGenJobId("ABCDEFGH1234"));
        EXPECT_FALSE(ValidGenJobId(std::string(33, 'a')));
        const std::string id = NewGenJobId();
        EXPECT_EQ(id.size(), 12u);
        EXPECT_TRUE(ValidGenJobId(id));
        EXPECT_NE(NewGenJobId(), id);
    }

    TEST(GenJobs, PhasesHaveNamesAndOnlyThreeAreEndings)
    {
        for (const GenJobPhase phase : {GenJobPhase::Receiving, GenJobPhase::Queued, GenJobPhase::Running, GenJobPhase::Done, GenJobPhase::Failed,
                 GenJobPhase::Cancelled})
        {
            EXPECT_EQ(ParseGenJobPhase(GenJobPhaseName(phase)), phase);
        }
        EXPECT_FALSE(ParseGenJobPhase("paused"));
        EXPECT_FALSE(GenJobEnded(GenJobPhase::Queued));
        EXPECT_FALSE(GenJobEnded(GenJobPhase::Running));
        EXPECT_TRUE(GenJobEnded(GenJobPhase::Done));
        EXPECT_TRUE(GenJobEnded(GenJobPhase::Failed));
        EXPECT_TRUE(GenJobEnded(GenJobPhase::Cancelled));
    }

    TEST(GenJobs, ARecordSurvivesItsFile)
    {
        GenJobRecord job;
        job.id = "k3x9a0b2c4d1";
        job.label = "lifter \"v3\"\nnight";
        job.peer = std::string(64, 'a');
        job.phase = GenJobPhase::Running;
        job.seq = 41;
        job.sentAt = 1700000000.25;
        job.startedAt = 1700000005.5;
        job.exitCode = -1;
        job.worker = "run";
        job.progress = 0.5f;
        job.message = "step 3/6";
        job.pid = 31337;
        job.pidStart = 987654321012ull;
        job.boot = "0f6e2a4c-1111-2222-3333-444455556666";
        const std::string json = EncodeGenJobRecord(job);
        const auto back = ParseGenJobRecord(json);
        ASSERT_TRUE(back) << json;
        GenJobRecord expected = job;
        // Labels are made safe to show on the way in.
        expected.label = SanitizeText(job.label, MaxGenLabelBytes);
        EXPECT_EQ(*back, expected);

        GenJobRecord done = job;
        done.phase = GenJobPhase::Done;
        done.exitCode = 3;
        done.outcome = "exit 3";
        done.progress = -1;
        done.pid = 0;
        done.label = "plain";
        EXPECT_EQ(ParseGenJobRecord(EncodeGenJobRecord(done)), done);

        EXPECT_FALSE(ParseGenJobRecord("{}"));
        EXPECT_FALSE(ParseGenJobRecord("{\"id\":\"../escape1\",\"state\":\"done\",\"seq\":1}"));
        EXPECT_FALSE(ParseGenJobRecord("{\"id\":\"k3x9a0b2c4d1\",\"state\":\"paused\",\"seq\":1}"));
        EXPECT_FALSE(ParseGenJobRecord("not json"));
        // Missing fields take their defaults; a bad worker name is dropped.
        const auto bare = ParseGenJobRecord("{\"id\":\"k3x9a0b2c4d1\",\"state\":\"queued\",\"seq\":2,\"worker\":\"a b\"}");
        ASSERT_TRUE(bare);
        EXPECT_EQ(bare->exitCode, -1);
        EXPECT_LT(bare->progress, 0);
        EXPECT_TRUE(bare->worker.empty());
    }

    TEST(GenJobs, TheListingSaysWhereEachJobStands)
    {
        GenJobListing running;
        running.record.id = "aaaaaaaa0001";
        running.record.label = "lifter";
        running.record.peer = "ab12";
        running.record.phase = GenJobPhase::Running;
        running.record.sentAt = 900;
        running.record.startedAt = 1000;
        running.record.progress = 0.25f;
        running.record.message = "step 1/4";
        running.record.worker = "run";
        running.peerName = "laptop";
        GenJobListing queued;
        queued.record.id = "aaaaaaaa0002";
        queued.record.label = "render";
        queued.record.phase = GenJobPhase::Queued;
        queued.record.sentAt = 1100;
        queued.position = 1;
        queued.peerName = "studio";
        GenJobListing done;
        done.record.id = "aaaaaaaa0003";
        done.record.label = "clip";
        done.record.phase = GenJobPhase::Done;
        done.record.sentAt = 100;
        done.record.startedAt = 200;
        done.record.endedAt = 260;
        done.record.exitCode = 0;
        done.record.outcome = "exit 0";
        done.peerName = "laptop";

        const std::string json = GenJobsJson({running, queued, done}, false, 1200);
        EXPECT_EQ(json.rfind("{\"attached\":false,\"jobs\":[{\"id\":\"aaaaaaaa0001\",\"label\":\"lifter\",\"for\":\"laptop\",\"peer\":\"ab12\",\"state\":\"running\"", 0), 0u) << json;
        EXPECT_NE(json.find("\"position\":null,\"sent\":300,\"ran\":200,\"ended\":null,\"progress\":0.25,\"message\":\"step 1/4\",\"exitCode\":null"), std::string::npos) << json;
        EXPECT_NE(json.find("\"state\":\"queued\",\"position\":1,\"sent\":100,\"ran\":null"), std::string::npos) << json;
        EXPECT_NE(json.find("\"state\":\"done\",\"position\":null,\"sent\":1100,\"ran\":60,\"ended\":940,\"progress\":null,\"message\":\"\",\"exitCode\":0,\"outcome\":\"exit 0\""), std::string::npos) << json;
        EXPECT_EQ(GenJobsJson({}, true, 0), "{\"attached\":true,\"jobs\":[]}");

        EXPECT_EQ(GenJobsText({running, queued, done}, true, 1200),
            "aaaaaaaa0001  running  lifter for laptop · 25% · step 1/4 · running 3m\n"
            "aaaaaaaa0002  queued   #1 · render for studio · sent 1m ago\n"
            "aaaaaaaa0003  done     clip for laptop · exit 0 · ended 15m ago\n"
            "An attached job runs now (gibson-gen status).");
        EXPECT_EQ(GenJobsText({}, false, 0), "No detached jobs.");
    }

    TEST(GenJobs, RepliesAndRequestsSurviveTheWire)
    {
        EXPECT_EQ(EncodeGenStartReply({"k3x9a0b2c4d1", 0}), (Fields{"STARTED", "k3x9a0b2c4d1"}));
        EXPECT_EQ(EncodeGenStartReply({"k3x9a0b2c4d1", 3}), (Fields{"QUEUED", "k3x9a0b2c4d1", "3"}));
        const auto queued = ParseGenStartReply({"QUEUED", "k3x9a0b2c4d1", "3"});
        ASSERT_TRUE(queued);
        EXPECT_EQ(queued->position, 3);
        EXPECT_EQ(ParseGenStartReply({"STARTED", "k3x9a0b2c4d1"})->position, 0);
        EXPECT_FALSE(ParseGenStartReply({"QUEUED", "k3x9a0b2c4d1", "0"}));
        EXPECT_FALSE(ParseGenStartReply({"STARTED", "../x"}));
        EXPECT_FALSE(ParseGenStartReply({"FAIL", HexEncode("no")}));

        EXPECT_EQ(EncodeGenAttachRequest({"k3x9a0b2c4d1", 12}), (Fields{"GENATTACH", "k3x9a0b2c4d1", "12"}));
        EXPECT_EQ(ParseGenAttachRequest({"GENATTACH", "k3x9a0b2c4d1", "12"})->from, 12u);
        EXPECT_FALSE(ParseGenAttachRequest({"GENATTACH", "k3x9a0b2c4d1", "-1"}));
        EXPECT_FALSE(ParseGenAttachRequest({"GENATTACH", "bad/id/here", "0"}));
        EXPECT_EQ(EncodeGenFetchRequest({"k3x9a0b2c4d1", true}), (Fields{"GENFETCH", "k3x9a0b2c4d1", "1"}));
        EXPECT_FALSE(ParseGenFetchRequest({"GENFETCH", "k3x9a0b2c4d1", "1"})->remove == false);
        EXPECT_FALSE(ParseGenFetchRequest({"GENFETCH", "k3x9a0b2c4d1", "yes"}));
        EXPECT_EQ(ParseGenJobIdRequest({"GENCANCEL", "k3x9a0b2c4d1"}, "GENCANCEL"), "k3x9a0b2c4d1");
        EXPECT_FALSE(ParseGenJobIdRequest({"GENCANCEL", "k3x9a0b2c4d1"}, "GENREMOVE"));
        EXPECT_FALSE(ParseGenJobIdRequest({"GENREMOVE", "x"}, "GENREMOVE"));

        EXPECT_EQ(EncodeGenAttachReply({GenJobPhase::Queued, 2}), (Fields{"OK", "queued", "2"}));
        const auto attached = ParseGenAttachReply({"OK", "running", "0"});
        ASSERT_TRUE(attached);
        EXPECT_EQ(attached->phase, GenJobPhase::Running);
        EXPECT_EQ(ParseGenAttachReply({"OK", "cancelled"})->position, 0);
        EXPECT_FALSE(ParseGenAttachReply({"OK", "receiving", "0"}));
        EXPECT_FALSE(ParseGenAttachReply({"ERR", "No such job on that computer."}));

        // An older Gibson does not know the verbs: the caller is told so plainly.
        EXPECT_NE(GenReplyError({"ERR", "unknown request"}).find("does not know detached jobs"), std::string::npos);
        EXPECT_EQ(GenReplyError({"ERR", "No such job on that computer."}), "No such job on that computer.");
        EXPECT_EQ(GenReplyError({}), "The connection was lost.");
    }

    TEST(GenJobs, HowAJobEndedComesFromWhatItsSupervisorLeft)
    {
        GenJobTrace exited;
        exited.status = 3;
        GenJobEnd end = DecideGenJobEnd(exited, 60, true);
        EXPECT_EQ(end.phase, GenJobPhase::Done);
        EXPECT_EQ(end.exitCode, 3);
        EXPECT_EQ(end.outcome, "exit 3");

        // A cancel wins over the code the stopped worker exited with.
        GenJobTrace cancelled{true, "Stopped by that computer's user.", false, 143};
        end = DecideGenJobEnd(cancelled, 60, true);
        EXPECT_EQ(end.phase, GenJobPhase::Cancelled);
        EXPECT_EQ(end.outcome, "Stopped by that computer's user.");
        EXPECT_EQ(DecideGenJobEnd(GenJobTrace{true, "", false, {}}, 60, true).outcome, "Cancelled.");

        GenJobTrace late{false, "", true, 143};
        end = DecideGenJobEnd(late, 60, true);
        EXPECT_EQ(end.phase, GenJobPhase::Failed);
        EXPECT_EQ(end.outcome, "Stopped after 60 seconds (gen-timeout).");

        end = DecideGenJobEnd({}, 60, false);
        EXPECT_EQ(end.phase, GenJobPhase::Failed);
        EXPECT_EQ(end.exitCode, -1);
        EXPECT_NE(end.outcome.find("while Gibson was not running"), std::string::npos);
        EXPECT_NE(DecideGenJobEnd({}, 60, true).outcome.find("killed"), std::string::npos);
    }

    TEST(GenJobs, AProcessStartTimeIsReadPastItsName)
    {
        const auto stat = ParseProcStat("4242 (my (odd) name) S 1 4242 4242 0 -1 4194560 120 0 0 0 0 0 0 0 20 0 1 0 987654 1234 56 18446744073709551615\n");
        ASSERT_TRUE(stat);
        EXPECT_EQ(stat->state, 'S');
        EXPECT_EQ(stat->start, 987654u);
        EXPECT_FALSE(ParseProcStat("4242 (sh) S 1 2"));
        EXPECT_FALSE(ParseProcStat("garbage"));
        // This very process.
        g_autofree char* own = nullptr;
        ASSERT_TRUE(g_file_get_contents("/proc/self/stat", &own, nullptr, nullptr));
        const auto self = ParseProcStat(own);
        ASSERT_TRUE(self);
        EXPECT_GT(self->start, 0u);
    }

    namespace
    {
        // Runs the supervisor in `folder` to its end; its exit status.
        int Supervise(const std::string& folder, int seconds, const std::string& body)
        {
            const std::vector<std::string> args = GenSupervisorArgv(seconds, "/bin/sh", "{ " + body + "\n} 1>&3 2>&4 3>&- 4>&-\n");
            std::vector<char*> argv;
            for (const std::string& arg : args)
            {
                argv.push_back(const_cast<char*>(arg.c_str()));
            }
            argv.push_back(nullptr);
            int status = -1;
            // In a session of its own, as Gibson starts it: its watchdog signals its whole group.
            g_spawn_sync(folder.c_str(), argv.data(), nullptr, G_SPAWN_DEFAULT, [](gpointer) { setsid(); }, nullptr, nullptr, nullptr, &status, nullptr);
            return status;
        }

        std::string Read(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            gsize length = 0;
            return g_file_get_contents(path.c_str(), &contents, &length, nullptr) ? std::string(contents, length) : std::string("<missing>");
        }
    }

    TEST(GenJobs, TheSupervisorLogsBothStreamsAndKeepsTheExitCode)
    {
        TestSupport::TempDir dir;
        Supervise(dir.Path(), 30, "echo out; echo 'PROGRESS 0.5 half' >&2; sh -c 'exit 7'");
        EXPECT_EQ(Read(dir / "status"), "7\n");
        EXPECT_EQ(Read(dir / "log"), "out\nPROGRESS 0.5 half\n");
        EXPECT_NE(Read(dir / "pid"), "<missing>");
        EXPECT_FALSE(g_file_test((dir / "timed-out").c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(GenJobs, TheSupervisorStopsAWorkerPastItsTime)
    {
        TestSupport::TempDir dir;
        const gint64 start = g_get_monotonic_time();
        Supervise(dir.Path(), 1, "echo started; exec sleep 30");
        const double took = static_cast<double>(g_get_monotonic_time() - start) / 1e6;
        EXPECT_LT(took, 10);
        EXPECT_TRUE(g_file_test((dir / "timed-out").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_EQ(Read(dir / "log").rfind("started\n", 0), 0u);
        EXPECT_EQ(DecideGenJobEnd({false, "", true, std::nullopt}, 1, true).phase, GenJobPhase::Failed);
    }
}
