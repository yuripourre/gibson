// Several generation jobs at once: needs, limits, who starts (GenSlots.h), the
// board of running jobs, and how it all goes over the wire, also to and from
// older Gibsons that run one job at a time.

#include "GenJobs.h"
#include "GenSlots.h"
#include "Generation.h"

#include "RemoteExec.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <glib.h>

namespace Gibson
{
    namespace
    {
        using Needs = std::vector<std::string>;
        using Line = std::vector<Needs>;

        GenLimits Limits(int jobs, std::map<std::string, int> resources = {})
        {
            GenLimits limits;
            limits.jobs = jobs;
            limits.resources = std::move(resources);
            return limits;
        }

        std::string Read(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            gsize length = 0;
            return g_file_get_contents(path.c_str(), &contents, &length, nullptr) ? std::string(contents, length) : std::string();
        }
    }

    TEST(GenNeeds, AreResourceNamesSortedEachOnce)
    {
        EXPECT_EQ(ParseGenNeeds("gpu"), (Needs{"gpu"}));
        EXPECT_EQ(ParseGenNeeds("GPU, cpu gpu"), (Needs{"cpu", "gpu"}));
        EXPECT_EQ(ParseGenNeeds(""), Needs{});
        EXPECT_EQ(ParseGenNeeds("vram-24g,disk.fast,io_2"), (Needs{"disk.fast", "io_2", "vram-24g"}));
        EXPECT_FALSE(ParseGenNeeds("../gpu"));
        EXPECT_FALSE(ParseGenNeeds("-gpu"));
        EXPECT_FALSE(ParseGenNeeds(std::string(33, 'a')));
        EXPECT_FALSE(ParseGenNeeds("a,b,c,d,e,f,g,h,i"));
        EXPECT_EQ(JoinGenNeeds({"cpu", "gpu"}), "cpu,gpu");
        EXPECT_EQ(MergeGenNeeds({"gpu"}, {"cpu", "gpu"}), (Needs{"cpu", "gpu"}));
        // Naming nothing: one cpu slot.
        EXPECT_EQ(GenNeedsOrDefault({}), Needs{"cpu"});
        EXPECT_EQ(GenNeedsOrDefault({"gpu"}), Needs{"gpu"});
    }

    TEST(GenNeeds, ComeFromTheSpecsTopLevelOnly)
    {
        std::string error;
        EXPECT_EQ(GenSpecNeeds(R"({"worker":"run","needs":"gpu"})", error), Needs{"gpu"});
        EXPECT_EQ(GenSpecNeeds(R"({"needs": ["gpu", "CPU"], "run": {"argv": ["x"]}})", error), (Needs{"cpu", "gpu"}));
        EXPECT_EQ(GenSpecNeeds(R"({"needs":"gpu,cpu"})", error), (Needs{"cpu", "gpu"}));
        // A "needs" inside something else is the worker's, not Gibson's.
        EXPECT_EQ(GenSpecNeeds(R"({"run":{"needs":"gpu","argv":["a\"b",{"x":[1,true,null]}]},"n":-1.5e3})", error), Needs{});
        EXPECT_EQ(GenSpecNeeds("{}", error), Needs{});
        // Not a JSON object: nothing named (the worker says what it thinks of it).
        EXPECT_EQ(GenSpecNeeds("not json", error), Needs{});
        EXPECT_TRUE(error.empty());
        EXPECT_FALSE(GenSpecNeeds(R"({"needs":3})", error));
        EXPECT_NE(error.find("\"needs\""), std::string::npos) << error;
        EXPECT_FALSE(GenSpecNeeds(R"({"needs":["gpu cpu"]})", error));
        EXPECT_FALSE(GenSpecNeeds(R"({"needs":["../x"]})", error));
    }

    TEST(GenCapabilities, AreRequiredByTheSpecAsNeedsAre)
    {
        std::string error;
        EXPECT_EQ(GenSpecRequires(R"({"worker":"run","requires":"Blender"})", error), Needs{"blender"});
        EXPECT_EQ(GenSpecRequires(R"({"requires":["comfyui-qwen-image","blender"],"needs":"gpu"})", error), (Needs{"blender", "comfyui-qwen-image"}));
        EXPECT_EQ(GenSpecRequires(R"({"needs":"gpu"})", error), Needs{});
        EXPECT_EQ(GenSpecRequires(R"({"run":{"requires":"blender"}})", error), Needs{});
        EXPECT_TRUE(error.empty());
        EXPECT_FALSE(GenSpecRequires(R"({"requires":["../x"]})", error));
        EXPECT_NE(error.find("\"requires\" must be a capability name"), std::string::npos) << error;
        EXPECT_FALSE(GenSpecRequires(R"({"requires":["a","b","c","d","e","f","g","h","i"]})", error));
        EXPECT_FALSE(GenSpecRequires(R"({"requires":true})", error));
    }

    TEST(GenCapabilities, AJobIsRefusedWhereOneItRequiresIsNotOffered)
    {
        const GenCapabilities offered{{"blender", "Blender 5.3"}, {"strata-vision", "openai:qwen36-35b-a3b@http://{host}:8080/v1"}};
        EXPECT_TRUE(GenRequiresRefusal(offered, {}).empty());
        EXPECT_TRUE(GenRequiresRefusal(offered, {"blender"}).empty());
        EXPECT_TRUE(GenRequiresRefusal(offered, {"blender", "strata-vision"}).empty());
        EXPECT_EQ(GenRequiresRefusal(offered, {"blender", "comfyui-qwen-image"}),
            "That computer does not offer comfyui-qwen-image; it offers: blender, strata-vision.");
        EXPECT_EQ(GenRequiresRefusal({}, {"a", "b"}, "studio"), "studio does not offer a, b; it offers: nothing.");
        // Reported with the slots, made safe to show; none is {}.
        GenLimits limits = Limits(1);
        EXPECT_NE(GenSlotsJson(limits, {}, {}).find(",\"capabilities\":{}}"), std::string::npos);
        limits.capabilities = offered;
        limits.capabilities["odd"] = "say \"hi\"\x1b[2J";
        const std::string json = GenSlotsJson(limits, {}, {});
        EXPECT_NE(json.find(",\"capabilities\":{\"blender\":\"Blender 5.3\",\"odd\":\"say \\\"hi\\\"[2J\",\"strata-vision\":"
                            "\"openai:qwen36-35b-a3b@http://{host}:8080/v1\"}}"),
            std::string::npos) << json;
    }

    TEST(GenCapabilities, RequestsCarryThemApartFromNeeds)
    {
        GenRequest request{"render", "{}", 0};
        request.required = {"blender"};
        // No needs: a "-" holds their place.
        Fields fields = EncodeGenRequest(request);
        ASSERT_EQ(fields.size(), 6u);
        EXPECT_EQ(fields[4], "-");
        EXPECT_EQ(fields[5], "blender");
        std::string error;
        auto parsed = ParseGenRequest(fields, error);
        ASSERT_TRUE(parsed) << error;
        EXPECT_TRUE(parsed->needs.empty());
        EXPECT_EQ(parsed->required, Needs{"blender"});
        request.needs = {"gpu"};
        request.required = {"comfyui", "blender"};
        parsed = ParseGenStartRequest(EncodeGenStartRequest(request), error);
        ASSERT_TRUE(parsed) << error;
        EXPECT_EQ(parsed->needs, Needs{"gpu"});
        EXPECT_EQ(parsed->required, (Needs{"blender", "comfyui"}));
        EXPECT_FALSE(ParseGenRequest({"GEN", "", "7b7d", "0", "-", "../x"}, error));
        EXPECT_EQ(error, "The job's requirements are not capability names.");
        EXPECT_FALSE(ParseGenRequest({"GEN", "", "7b7d", "0", "-", "a,b,c,d,e,f,g,h,i"}, error));
        // "-" stands for no needs only beside requirements.
        EXPECT_FALSE(ParseGenRequest({"GEN", "", "7b7d", "0", "-"}, error));
    }

    TEST(GenSlots, LimitsDefaultToOneJobAtATime)
    {
        const GenLimits limits;
        EXPECT_EQ(limits.jobs, 1);
        EXPECT_TRUE(limits.resources.empty());
        // Nothing runs: the first in line starts, the rest wait in order.
        EXPECT_EQ(PickGenStarts(limits, {}, Line{{}, {"gpu"}, {}}), (std::vector<size_t>{0}));
        // Something runs: nothing starts, whatever it needs.
        EXPECT_TRUE(PickGenStarts(limits, {{{"cpu", 0}}}, Line{{"gpu"}, {}}).empty());
        EXPECT_FALSE(GenFitsBehind(limits, {{{"cpu", 0}}}, {}, {"gpu"}));
        // Nothing runs but something waits: an attached job does not go first.
        EXPECT_FALSE(GenFitsBehind(limits, {}, Line{{}}, {}));
        EXPECT_TRUE(GenFitsBehind(limits, {}, {}, {}));
    }

    TEST(GenSlots, TwoCpuJobsRunTogetherWhenCpuIsTwo)
    {
        const GenLimits limits = Limits(4, {{"cpu", 2}});
        EXPECT_EQ(PickGenStarts(limits, {}, Line{{}, {}, {}}), (std::vector<size_t>{0, 1}));
        // Each in a slot of its own.
        const GenSlotMap first = TakeGenSlots({}, {});
        EXPECT_EQ(first, (GenSlotMap{{"cpu", 0}}));
        EXPECT_EQ(TakeGenSlots({first}, {"cpu"}), (GenSlotMap{{"cpu", 1}}));
        // Both taken: a third cpu job waits.
        EXPECT_TRUE(PickGenStarts(limits, {{{"cpu", 0}}, {{"cpu", 1}}}, Line{{}}).empty());
        // A slot set free is taken again, the lowest first.
        EXPECT_EQ(TakeGenSlots({{{"cpu", 1}}}, {}), (GenSlotMap{{"cpu", 0}}));
    }

    TEST(GenSlots, AGpuJobAndACpuJobRunTogether)
    {
        const GenLimits limits = Limits(2, {{"gpu", 1}, {"cpu", 1}});
        EXPECT_EQ(PickGenStarts(limits, {}, Line{{"gpu"}, {"cpu"}}), (std::vector<size_t>{0, 1}));
        // The GPU training runs: a CPU job starts beside it, a second GPU job does not.
        const std::vector<GenSlotMap> training{{{"gpu", 0}}};
        EXPECT_TRUE(GenFitsBehind(limits, training, {}, {"cpu"}));
        EXPECT_FALSE(GenFitsBehind(limits, training, {}, {"gpu"}));
        // A job that needs both waits for both.
        EXPECT_TRUE(PickGenStarts(limits, training, Line{{"cpu", "gpu"}}).empty());
        // The total still bounds it all.
        EXPECT_TRUE(PickGenStarts(Limits(1, {{"gpu", 1}, {"cpu", 1}}), training, Line{{"cpu"}}).empty());
    }

    TEST(GenSlots, AThirdWaitsAndStartsWhenOneEnds)
    {
        const GenLimits limits = Limits(2);
        std::vector<GenSlotMap> running{{{"cpu", 0}}, {{"cpu", 1}}};
        EXPECT_TRUE(PickGenStarts(limits, running, Line{{}}).empty());
        running.pop_back();
        EXPECT_EQ(PickGenStarts(limits, running, Line{{}}), std::vector<size_t>{0});
        // A resource with no limit set is bounded by the total only.
        EXPECT_EQ(PickGenStarts(Limits(3), {}, Line{{"gpu"}, {"gpu"}, {"gpu"}, {"gpu"}}), (std::vector<size_t>{0, 1, 2}));
    }

    TEST(GenSlots, AFittingJobPassesAWaitingOneWhichIsNotStarved)
    {
        // A GPU computer: one GPU job, two CPU jobs, three at once.
        const GenLimits limits = Limits(3, {{"gpu", 1}, {"cpu", 2}});
        const GenSlotMap training{{"gpu", 0}};
        // A second GPU job waits for the GPU; the CPU jobs behind it go past it.
        EXPECT_EQ(PickGenStarts(limits, {training}, Line{{"gpu"}, {"cpu"}, {"cpu"}}), (std::vector<size_t>{1, 2}));
        // The training ends: the GPU job goes first, ahead of the CPU job that came after it.
        const std::vector<GenSlotMap> cpus{{{"cpu", 0}}, {{"cpu", 1}}};
        EXPECT_EQ(PickGenStarts(limits, cpus, Line{{"gpu"}, {"cpu"}}), std::vector<size_t>{0});

        // A job that waits claims a slot of each thing it needs, so the ones passing
        // it never take what it waits for: a GPU+CPU job waiting for the GPU keeps
        // one CPU slot back, and starts the moment the GPU is free.
        std::vector<GenSlotMap> running{training};
        Line line{{"cpu", "gpu"}};
        for (int arrived = 0; arrived < 10; ++arrived)
        {
            // CPU jobs keep coming; at most one runs beside the training, never two.
            line.push_back({"cpu"});
            for (const size_t pick : PickGenStarts(limits, running, line))
            {
                ASSERT_NE(pick, 0u);
                running.push_back(TakeGenSlots(running, line[pick]));
                line.erase(line.begin() + static_cast<std::ptrdiff_t>(pick));
            }
            EXPECT_EQ(running.size(), 2u);
            // The CPU job beside it ends now and then; another takes its slot.
            if (arrived % 3 == 2)
            {
                running.pop_back();
            }
        }
        // The training ends: the waiting job has its GPU and its CPU slot.
        running.erase(running.begin());
        EXPECT_EQ(PickGenStarts(limits, running, line).front(), 0u);

        // Waiting for the total alone (every slot of its own free): the oldest gets the first freed.
        const GenLimits two = Limits(2, {{"gpu", 1}});
        EXPECT_EQ(PickGenStarts(two, {{{"cpu", 0}}}, Line{{"gpu"}, {"cpu"}}), std::vector<size_t>{0});
    }

    TEST(GenSlots, AResourceSetToZeroIsRefusedAndClaimsNothing)
    {
        const GenLimits limits = Limits(2, {{"gpu", 0}});
        EXPECT_EQ(GenNeedsRefusal(limits, {"gpu"}), "That computer runs no jobs that need gpu (gpu = 0 in its gibson.conf).");
        EXPECT_TRUE(GenNeedsRefusal(limits, {"cpu"}).empty());
        EXPECT_EQ(PickGenStarts(limits, {}, Line{{"gpu"}, {}}), std::vector<size_t>{1});
    }

    TEST(GenSlots, TheWorkerIsToldItsSlots)
    {
        const GenLimits limits = Limits(3, {{"gpu", 2}});
        const auto environment = GenSlotsEnvironment(limits, {{"cpu", 1}, {"gpu", 0}});
        EXPECT_EQ(environment, (std::vector<std::pair<std::string, std::string>>{{"GIBSON_NEEDS", "cpu,gpu"}, {"GIBSON_SLOTS", "cpu:1,gpu:0/2"}}));
        const std::string script = GenWorkerScript("tm worker", "run", "/j", environment);
#ifndef _WIN32
        EXPECT_EQ(script, "{ export GIBSON_NEEDS='cpu,gpu' GIBSON_SLOTS='cpu:1,gpu:0/2'\ntm worker run '/j'\n} 1>&3 2>&4 3>&- 4>&-\n");
        // Without any, as before.
        EXPECT_EQ(GenWorkerScript("tm worker", "run", "/j"), "{ tm worker run '/j'\n} 1>&3 2>&4 3>&- 4>&-\n");
#else
        EXPECT_NE(script.find("tm worker run"), std::string::npos);
        EXPECT_NE(GenWorkerScript("tm worker", "run", "/j").find("tm worker run"), std::string::npos);
#endif
        EXPECT_EQ(EncodeGenSlots({{"cpu", 1}, {"gpu", 0}}), "cpu:1,gpu:0");
        EXPECT_EQ(ParseGenSlots("cpu:1,gpu:0"), (GenSlotMap{{"cpu", 1}, {"gpu", 0}}));
        EXPECT_EQ(ParseGenSlots(""), GenSlotMap{});
        EXPECT_FALSE(ParseGenSlots("cpu"));
        EXPECT_FALSE(ParseGenSlots("cpu:-1"));
        EXPECT_FALSE(ParseGenSlots("../x:1"));
    }

    TEST(GenSlots, CapsSayWhatIsTakenAndFree)
    {
        const GenLimits limits = Limits(3, {{"gpu", 1}, {"cpu", 2}});
        // The training holds the GPU and a CPU job a CPU slot; a CPU+GPU job waits, claiming the other CPU slot.
        const std::string json = GenSlotsJson(limits, {{{"gpu", 0}}, {{"cpu", 0}}}, Line{{"cpu", "gpu"}});
        EXPECT_EQ(json, "{\"jobs\":{\"limit\":3,\"running\":2,\"free\":1},\"resources\":{\"cpu\":{\"limit\":2,\"used\":1,\"free\":0},"
                        "\"gpu\":{\"limit\":1,\"used\":1,\"free\":0}},\"default\":\"cpu\",\"queued\":1,\"capabilities\":{}}");
        EXPECT_EQ(GenSlotsText(limits, {{{"gpu", 0}}, {{"cpu", 0}}}), "2 of 3 jobs · cpu 1 of 2 · gpu 1 of 1");
        // A resource with no limit shows while a job holds it.
        EXPECT_NE(GenSlotsJson(Limits(1), {{{"disk", 0}}}, {}).find("\"disk\":{\"limit\":null,\"used\":1,\"free\":null}"), std::string::npos);

        // Added to the worker's own JSON object, as GENCAPS answers.
        EXPECT_EQ(GenCapsWithSlots("{\"worker\":\"tm\"}\n", "{}"), "{\"worker\":\"tm\",\"slots\":{}}");
        EXPECT_EQ(GenCapsWithSlots("{ }", "{}"), "{\"slots\":{}}");
        EXPECT_EQ(GenCapsWithSlots("[1]", "{}"), "[1]");
        EXPECT_EQ(GenCapsWithSlots("plain text", "{}"), "plain text");
    }

    TEST(GenSlots, RequestsCarryTheirNeedsOnlyWhenTheyNameSome)
    {
        GenRequest request{"train", "{}", 1};
        EXPECT_EQ(EncodeGenRequest(request).size(), 4u);
        EXPECT_EQ(EncodeGenStartRequest(request).size(), 4u);
        request.needs = {"cpu", "gpu"};
        const Fields start = EncodeGenStartRequest(request);
        ASSERT_EQ(start.size(), 5u);
        EXPECT_EQ(start[4], "cpu,gpu");
        std::string error;
        const auto parsed = ParseGenStartRequest(start, error);
        ASSERT_TRUE(parsed) << error;
        EXPECT_EQ(parsed->needs, (Needs{"cpu", "gpu"}));
        EXPECT_EQ(ParseGenRequest(EncodeGenRequest(request), error)->needs, (Needs{"cpu", "gpu"}));
        // An older caller's four fields: nothing named.
        EXPECT_TRUE(ParseGenRequest({"GEN", "", "7b7d", "0"}, error)->needs.empty());
        EXPECT_FALSE(ParseGenRequest({"GEN", "", "7b7d", "0", "../gpu"}, error));
        EXPECT_EQ(error, "The job's needs are not resource names.");
        EXPECT_FALSE(ParseGenRequest({"GEN", "", "7b7d", "0", ""}, error));
        EXPECT_TRUE(IsUnknownRequest({"ERR", "unknown request"}));
        EXPECT_FALSE(IsUnknownRequest({"ERR", "Busy with another job."}));
    }

    TEST(GenSlots, SeveralJobsTravelInOneGenJobFrameThatOlderGibsonsStillRead)
    {
        PeerGenJob first;
        first.running = true;
        first.label = "lifter";
        first.progress = 0.5f;
        first.elapsed = 600;
        first.worker = "run";
        first.queued = 2;
        first.limit = 3;
        PeerGenJob second;
        second.running = true;
        second.label = "render";
        second.progress = -1;
        second.message = "loading";
        second.elapsed = 30;
        second.worker = "tm";
        const Fields frame = EncodeGenJob(first, {second});
        // The first eight fields are the frame an older Gibson knows, about the first job.
        EXPECT_EQ(Fields(frame.begin(), frame.begin() + 8), (Fields{"GENJOB", "1", HexEncode("lifter"), "500", "", "600", HexEncode("run"), "2"}));
        // Then the limit and the jobs beside it, then (read by no older Gibson) which hold a GPU slot and how many there are.
        EXPECT_EQ(Fields(frame.begin() + 8, frame.end()),
            (Fields{"3", "1", HexEncode("render"), "-1", HexEncode("loading"), "30", HexEncode("tm"), "00", "0"}));
        std::vector<PeerGenJob> others;
        const auto back = ParseGenJob(frame, &others);
        ASSERT_TRUE(back);
        EXPECT_EQ(back->label, "lifter");
        EXPECT_EQ(back->limit, 3);
        EXPECT_EQ(back->queued, 2);
        ASSERT_EQ(others.size(), 1u);
        EXPECT_TRUE(others[0].running);
        EXPECT_EQ(others[0].label, "render");
        EXPECT_LT(others[0].progress, 0);
        EXPECT_EQ(others[0].message, "loading");
        EXPECT_DOUBLE_EQ(others[0].elapsed, 30);
        EXPECT_EQ(others[0].worker, "tm");

        // From an older Gibson (six or eight fields): one job, no limit said, nothing beside it.
        others = {second};
        const auto old = ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "0", HexEncode("run"), "1"}, &others);
        ASSERT_TRUE(old);
        EXPECT_EQ(old->limit, 0);
        EXPECT_TRUE(others.empty());
        EXPECT_TRUE(ParseGenJob({"GENJOB", "1", HexEncode("x"), "5", "", "0"}, &others));
        // A broken job beside the first spoils only the others; a short list too.
        Fields broken = frame;
        broken[10] = "zz";
        ASSERT_TRUE(ParseGenJob(broken, &others));
        EXPECT_TRUE(others.empty());
        Fields shortList = frame;
        shortList[9] = "2";
        ASSERT_TRUE(ParseGenJob(shortList, &others));
        EXPECT_TRUE(others.empty());
        // Idle: nothing beside it is sent, only the GPU tail.
        EXPECT_EQ(EncodeGenJob(PeerGenJob{}, {second}).size(), 12u);
    }

    TEST(GenSlots, TheBoardKeepsEveryRunningJobAndTheLastOneThatEnded)
    {
        GenBoard board;
        EXPECT_TRUE(board.Running().empty());
        const auto lifter = board.Begin("k3x9a0b2c4d1", "ab12", "lifter", 100, "k3x9a0b2c4d1", {"gpu"});
        const auto render = board.Begin(board.NewAttachedKey(), "cd34", "render", 200, {}, {"cpu"});
        // One found running when Gibson started began before both.
        board.Begin("old0job0id00", "ab12", "older", 50, "old0job0id00");
        lifter->Line("WORKER run");
        lifter->Line("PROGRESS 0.25 a quarter");
        render->Line("WORKER tm");
        const auto running = board.Running();
        ASSERT_EQ(running.size(), 3u);
        EXPECT_EQ(running[0].second.label, "older");
        EXPECT_EQ(running[1].first, "k3x9a0b2c4d1");
        EXPECT_EQ(running[1].second.needs, Needs{"gpu"});
        EXPECT_FLOAT_EQ(running[1].second.progress, 0.25f);
        EXPECT_EQ(running[2].first, "attached-1");
        EXPECT_EQ(board.Find("attached-1"), render);
        EXPECT_NE(board.NewAttachedKey(), "attached-1");

        // This computer's user stops the ones a figure has; the others run on.
        EXPECT_EQ(board.RequestStop([](const GenJobSnapshot& job) { return job.worker == "tm"; }), 1);
        EXPECT_TRUE(render->StopRequested());
        EXPECT_FALSE(lifter->StopRequested());

        board.End("attached-1", "Stopped by that computer's user.", 300);
        EXPECT_EQ(board.Running().size(), 2u);
        EXPECT_FALSE(board.Find("attached-1"));
        EXPECT_EQ(board.Last().lastLabel, "render");
        // Ending one that never began (it failed before it started) changes nothing.
        board.End("attached-9", "connection lost", 310);
        EXPECT_EQ(board.Last().lastOutcome, "Stopped by that computer's user.");
        EXPECT_EQ(board.RequestStop(), 2);
    }

    TEST(GenSlots, StatusListsEveryRunningJob)
    {
        GenJobSnapshot lifter;
        lifter.running = true;
        lifter.label = "lifter";
        lifter.id = "k3x9a0b2c4d1";
        lifter.needs = {"gpu"};
        lifter.worker = "run";
        lifter.startedAt = 1000;
        lifter.progress = 0.25f;
        lifter.message = "step 15000/60000";
        GenJobSnapshot render;
        render.running = true;
        render.label = "render";
        render.needs = {"cpu"};
        render.startedAt = 1555;
        GenStatusView view;
        view.running = {lifter, render};
        view.names = {"laptop", "studio"};
        view.queued = 1;
        view.limit = 3;
        view.slotsJson = "{}";
        view.slotsText = "2 of 3 jobs · gpu 1 of 1";
        const std::string json = GenStatusJson(view, 1600);
        // The first job where older callers read it, then each of them.
        EXPECT_EQ(json.rfind("{\"running\":true,\"label\":\"lifter\",\"for\":\"laptop\",\"job\":\"k3x9a0b2c4d1\",\"elapsed\":600,", 0), 0u) << json;
        EXPECT_NE(json.find(",\"jobs\":[{\"label\":\"lifter\""), std::string::npos) << json;
        EXPECT_NE(json.find("\"worker\":\"run\",\"needs\":[\"gpu\"]},{\"label\":\"render\",\"for\":\"studio\",\"elapsed\":45"), std::string::npos) << json;
        EXPECT_NE(json.find("\"queued\":1,\"slots\":{}"), std::string::npos) << json;
        EXPECT_EQ(GenStatusText(view, 1600), "Running 2 of 3 jobs · gpu 1 of 1 · 1 queued\n"
                                             "lifter for laptop: 25% · step 15000/60000 · running 10m, about 30m left\n"
                                             "render for studio: running 45s");
        // One job on a computer that runs one at a time reads as it always has.
        view.running = {lifter};
        view.limit = 1;
        EXPECT_EQ(GenStatusText(view, 1600), "lifter for laptop: 25% · step 15000/60000 · running 10m, about 30m left · 1 queued");
    }

    TEST(GenSlots, JobRecordsKeepTheirNeedsAndOlderOnesHaveNone)
    {
        GenJobRecord job;
        job.id = "k3x9a0b2c4d1";
        job.label = "lifter";
        job.phase = GenJobPhase::Running;
        job.seq = 4;
        job.needs = {"cpu", "gpu"};
        job.slots = {{"cpu", 1}, {"gpu", 0}};
        const std::string json = EncodeGenJobRecord(job);
        EXPECT_NE(json.find("\"needs\": \"cpu,gpu\""), std::string::npos) << json;
        EXPECT_NE(json.find("\"slots\": \"cpu:1,gpu:0\""), std::string::npos) << json;
        EXPECT_EQ(ParseGenJobRecord(json), job);
        const auto older = ParseGenJobRecord(R"({"id":"k3x9a0b2c4d1","state":"queued","seq":1})");
        ASSERT_TRUE(older);
        EXPECT_TRUE(older->needs.empty());
        EXPECT_TRUE(older->slots.empty());
    }

    TEST(GenSlots, AJobAnOlderGibsonTookInIsTakenToNeedEverythingWithALimit)
    {
        TestSupport::TempDir home;
        const std::string jobs = home / "jobs";
        // What an older Gibson left: a job waiting, which said nothing of what it needs, and one sent since that needs the GPU.
        for (const auto& [id, extra] : std::vector<std::pair<std::string, std::string>>{{"old0job0id00", ""}, {"new0job0id00", ",\"needs\":\"gpu\""}})
        {
            home.MakeFolder("jobs/" + id + "/inputs");
            home.MakeFolder("jobs/" + id + "/out");
            home.MakeFile("jobs/" + id + "/job.json", "{\"id\":\"" + id + "\",\"state\":\"queued\",\"seq\":" + (id[0] == 'o' ? "1" : "2") + extra + "}");
        }
        GenSettings settings;
        // Off, so nothing starts: only what Start() reads back is looked at.
        settings.enabled = false;
        settings.limits = Limits(3, {{"gpu", 1}, {"cpu", 2}, {"npu", 0}});
        GenJobs queue(settings, jobs);
        queue.Start();
        const auto old = queue.Find("old0job0id00");
        ASSERT_TRUE(old);
        // It runs alone, as it would have there: every resource with a limit (not the one set to 0).
        EXPECT_EQ(old->record.needs, (Needs{"cpu", "gpu"}));
        EXPECT_NE(Read(jobs + "/old0job0id00/job.json").find("\"needs\": \"cpu,gpu\""), std::string::npos);
        EXPECT_EQ(queue.Find("new0job0id00")->record.needs, Needs{"gpu"});
        EXPECT_EQ(queue.Queued(), 2);
        EXPECT_NE(queue.SlotsJson().find("\"queued\":2"), std::string::npos) << queue.SlotsJson();
        queue.Stop();

        // The owner set gpu to 0 since: a waiting GPU job can never run, so it fails with why.
        settings.limits.resources["gpu"] = 0;
        GenJobs again(settings, jobs);
        again.Start();
        const auto refused = again.Find("new0job0id00");
        ASSERT_TRUE(refused);
        EXPECT_EQ(refused->record.phase, GenJobPhase::Failed);
        EXPECT_NE(refused->record.outcome.find("no jobs that need gpu"), std::string::npos) << refused->record.outcome;
        again.Stop();
    }

    TEST(GenSlots, TheOldestEndedJobsGoPastTheNumberKept)
    {
        TestSupport::TempDir home;
        const std::string jobs = home / "jobs";
        const double now = static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC;
        // Three that ended long ago, the oldest first, one that just ended, and one waiting.
        const auto make = [&](const std::string& id, const std::string& state, double endedAt) {
            home.MakeFolder("jobs/" + id + "/inputs");
            home.MakeFolder("jobs/" + id + "/out");
            home.MakeFile("jobs/" + id + "/job.json",
                "{\"id\":\"" + id + "\",\"state\":\"" + state + "\",\"seq\":1,\"endedAt\":" + std::to_string(endedAt) + ",\"needs\":\"cpu\"}");
        };
        make("aaaa0job0id0", "done", now - 30000);
        make("bbbb0job0id0", "failed", now - 20000);
        make("cccc0job0id0", "cancelled", now - 10000);
        make("dddd0job0id0", "done", now);
        make("eeee0job0id0", "queued", 0);
        GenSettings settings;
        settings.enabled = false;
        int kept = 2;
        settings.endedKept = [&] { return kept; };
        GenJobs queue(settings, jobs);
        queue.Start();
        queue.Trim();
        EXPECT_FALSE(queue.Find("aaaa0job0id0"));
        EXPECT_FALSE(queue.Find("bbbb0job0id0"));
        EXPECT_FALSE(g_file_test((jobs + "/aaaa0job0id0").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(queue.Find("cccc0job0id0"));
        // Fewer now: it counts at once, but the one that just ended stays, and the one waiting is not counted.
        kept = 1;
        queue.Trim();
        EXPECT_FALSE(queue.Find("cccc0job0id0"));
        EXPECT_TRUE(queue.Find("dddd0job0id0"));
        EXPECT_TRUE(queue.Find("eeee0job0id0"));
        queue.Stop();
    }

    TEST(GenSlots, SpecWorkerIsTheNameAtTheTop)
    {
        EXPECT_EQ(GenSpecWorker(R"({"worker":"update","needs":"gpu","run":{"argv":["true"]}})"), "update");
        EXPECT_EQ(GenSpecWorker(R"({"needs":"cpu"})"), "");
        EXPECT_EQ(GenSpecWorker(R"({"worker":["update"]})"), "");
        EXPECT_EQ(GenSpecWorker("not json"), "");
    }
}
