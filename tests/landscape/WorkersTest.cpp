#include "Station.h"
#include "WorkerFigure.h"
#include "parts/IslandBuilder.h"
#include "parts/PeersPart.h"
#include "parts/WorkersBuilder.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        PeerView Peer(const std::string& fingerprint, const std::string& name, PeerState state, bool self = false)
        {
            PeerView peer;
            peer.fingerprint = fingerprint;
            peer.name = name;
            peer.state = state;
            peer.paired = true;
            peer.self = self;
            return peer;
        }

        LandContext Context()
        {
            LandContext context;
            context.district = {0, -10, 20};
            context.hasArea = true;
            return context;
        }

        LandGeometry Build(const std::vector<PeerView>& peers)
        {
            PeersPart part;
            part.Set(peers);
            LandContext context = Context();
            LandGeometry out;
            part.Build(context, out);
            return out;
        }

        // How many of `mesh` are drawn.
        size_t Count(const LandGeometry& out, const std::shared_ptr<const ModelMesh>& mesh)
        {
            const auto found = std::find_if(out.models.begin(), out.models.end(), [&](const ModelDrawBatch& b) { return b.mesh == mesh; });
            return found == out.models.end() ? 0 : found->instances.size();
        }

        // Figures drawn: each has a hat, at work or not.
        size_t Figures(const LandGeometry& out)
        {
            return Count(out, WorkerFigure().hat);
        }

        const LandBox* BoxFor(const LandGeometry& out, const std::string& uri)
        {
            const auto found = std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.uri == uri; });
            return found == out.boxes.end() ? nullptr : &*found;
        }

        bool HasLabel(const LandGeometry& out, const std::string& text)
        {
            return std::any_of(out.labels.begin(), out.labels.end(), [&](const LandLabel& label) { return label.text == text; });
        }

        const ModelDrawBatch& Batch(const LandGeometry& out, const std::shared_ptr<const ModelMesh>& mesh)
        {
            return *std::find_if(out.models.begin(), out.models.end(), [&](const ModelDrawBatch& b) { return b.mesh == mesh; });
        }
    }

    TEST(WorkerFigure, IsMeshesStandingOnTheFloor)
    {
        const WorkerFigureMeshes& meshes = WorkerFigure();
        for (const auto& mesh : {meshes.body, meshes.boots, meshes.hat, meshes.mark})
        {
            ASSERT_TRUE(mesh);
            EXPECT_FALSE(mesh->indices.empty());
            EXPECT_EQ(mesh->indices.size() % 3, 0u);
            for (const ModelVertex& vertex : mesh->vertices)
            {
                EXPECT_GE(vertex.position[1], -0.001f);
                EXPECT_LE(vertex.position[1], mesh->size.y + 0.001f);
            }
            for (uint32_t index : mesh->indices)
            {
                EXPECT_LT(index, mesh->vertices.size());
            }
        }
    }

    TEST(Workers, AFiguresColorsAreItsWorkerTypes)
    {
        const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        // The default worker: yellow, with a green plus.
        const WorkerColors standard = WorkerColorsOf("run");
        EXPECT_TRUE(same(standard.hat, Hex(0xffd84a)));
        EXPECT_TRUE(same(standard.cross, Hex(0x1e9e4a)));
        // Any other: the same by its name, every time, never the default's yellow or a green.
        const std::vector<std::string> names{"tm", "moddern", "comfy", "blender", "ardy", "kimodo", "w0", "w1", "w2", "w3"};
        std::vector<Vec3> hats;
        for (const std::string& name : names)
        {
            const WorkerColors colors = WorkerColorsOf(name);
            EXPECT_TRUE(same(colors.hat, WorkerColorsOf(name).hat)) << name;
            EXPECT_FALSE(same(colors.hat, standard.hat)) << name;
            EXPECT_FALSE(colors.hat.y > colors.hat.x && colors.hat.y > colors.hat.z) << name << " is green";
            // A dark plus, which reads on all of them.
            EXPECT_LT(colors.cross.x + colors.cross.y + colors.cross.z, 1.0f) << name;
            if (std::none_of(hats.begin(), hats.end(), [&](Vec3 hat) { return same(hat, colors.hat); }))
            {
                hats.push_back(colors.hat);
            }
        }
        // Worker types differ from one another, as far as the colors go.
        EXPECT_GE(hats.size(), 4u);
        // A GPU job is violet whatever its worker, and no worker is violet (or orange, hot) by its name;
        // the update being installed stays red.
        const WorkerColors gpu = WorkerColorsOf("run", true);
        EXPECT_TRUE(same(gpu.hat, Hex(0xa86bff)));
        EXPECT_TRUE(same(WorkerColorsOf("tm", true).hat, gpu.hat));
        EXPECT_LT(gpu.cross.x + gpu.cross.y + gpu.cross.z, 1.0f);
        EXPECT_TRUE(std::none_of(hats.begin(), hats.end(), [&](Vec3 hat) { return same(hat, gpu.hat); }));
        EXPECT_TRUE(same(WorkerColorsOf(UpdateWorkerName, true).hat, WorkerColorsOf(UpdateWorkerName).hat));
    }

    TEST(Workers, GpuJobsAndFreeGpuSlotsWearViolet)
    {
        // Three at once, one of them on the GPU (gen-jobs=3, [gen-resources] gpu=1 cpu=2), as Hunyuan is.
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"run", true, "", ""}};
        peer.gen.running = true;
        peer.gen.label = "handles";
        peer.gen.worker = "run";
        peer.gen.limit = 3;
        peer.gen.gpuSlots = 1;
        PeerGenJob corpus = peer.gen;
        corpus.label = "corpus";
        corpus.limit = 0;
        corpus.gpuSlots = 0;
        peer.otherGen = {corpus};
        // Two CPU jobs: the free slot left is the GPU's.
        std::vector<PadFigure> figures = PadFigures(peer);
        ASSERT_EQ(figures.size(), 3u);
        EXPECT_FALSE(figures[0].gpu);
        EXPECT_FALSE(figures[1].gpu);
        EXPECT_TRUE(figures[2].gpu);
        LandGeometry out = Build({peer});
        const ModelDrawBatch& hats = Batch(out, WorkerFigure().hat);
        ASSERT_EQ(hats.instances.size(), 3u);
        EXPECT_FLOAT_EQ(hats.instances[0].tint[0], WorkerColorsOf("run").hat.x);
        EXPECT_FLOAT_EQ(hats.instances[2].tint[2], WorkerColorsOf("run", true).hat.z);
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/run/free1")->pick.title, "Hunyuan · free GPU slot");
        // The GPU taken by the second job: it is orange, and the free slot is a CPU one.
        peer.otherGen[0].gpu = true;
        figures = PadFigures(peer);
        EXPECT_TRUE(figures[1].gpu);
        EXPECT_FALSE(figures[2].gpu);
        out = Build({peer});
        EXPECT_FLOAT_EQ(Batch(out, WorkerFigure().hat).instances[1].tint[2], WorkerColorsOf("run", true).hat.z);
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/run/free1")->pick.title, "Hunyuan · free slot");
        // An older Gibson does not say how many GPU slots it has: no orange free slot.
        peer.otherGen[0].gpu = false;
        peer.gen.gpuSlots = 0;
        EXPECT_FALSE(PadFigures(peer)[2].gpu);
    }

    TEST(Workers, StandWellBehindThePortsAndClearOfThePieces)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"run", true, "", ""}};
        peer.stats.known = true;
        peer.stats.ports = {{22, PortListening}};
        const LandGeometry out = Build({peer});
        const LandBox* slot = BoxFor(out, "gibson-worker://b/run/free1");
        const auto titled = [&](const std::string& title) {
            return std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.title == title; });
        };
        const auto port = titled("Hunyuan · Port 22");
        const auto cpu = titled("Hunyuan · CPU");
        ASSERT_TRUE(slot);
        ASSERT_NE(port, out.boxes.end());
        ASSERT_NE(cpu, out.boxes.end());
        // A clear step of floor between the figures and the plates in front of them.
        EXPECT_GT(port->min.z - slot->max.z, 0.6f);
        EXPECT_GT(slot->min.z, cpu->max.z);
    }

    TEST(Workers, AnUnconfiguredComputerShowsOneFreeSlotInTheDefaultColor)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"tm", true, "", "image,video"}, {"moddern", false, "model missing", ""}, {"run", true, "", "run"}};
        const LandGeometry out = Build({peer});
        // It says no limit (one job at a time) and runs nothing: one idle figure, its hat on the floor.
        EXPECT_EQ(Figures(out), 1u);
        EXPECT_EQ(Count(out, WorkerFigure().mark), 1u);
        EXPECT_EQ(Count(out, WorkerFigure().body), 0u);
        EXPECT_FALSE(HasLabel(out, "tm"));
        const ModelDrawBatch& hats = Batch(out, WorkerFigure().hat);
        EXPECT_FLOAT_EQ(hats.instances[0].tint[0], WorkerColorsOf("run").hat.x);
        EXPECT_FLOAT_EQ(hats.instances[0].tint[2], WorkerColorsOf("run").hat.z);
        const ModelDrawBatch& marks = Batch(out, WorkerFigure().mark);
        EXPECT_FLOAT_EQ(marks.instances[0].tint[1], WorkerColorsOf("run").cross.y);
        const LandBox* slot = BoxFor(out, "gibson-worker://b/run/free1");
        ASSERT_TRUE(slot);
        EXPECT_EQ(slot->pick.title, "Hunyuan · free slot");
        EXPECT_EQ(slot->pick.detail, "Ready for a job\nWorkers: tm, moddern (not ready), run\nRight-click for more");
        // On the island's pad, in front of its pieces.
        const Vec3 island = IslandCenter(Context().district, 0, PeersPart::MaxDoors);
        EXPECT_GT(slot->min.z, island.z);
        EXPECT_LT(slot->max.z, IslandFrontEdge(island));
        EXPECT_FLOAT_EQ(slot->min.y, IslandScale().padHeight);
        // Nothing moves while it is idle.
        PeersPart part;
        part.Set({peer});
        EXPECT_FALSE(part.ChangesOverTime(Context(), 0));

        // The default worker not ready: the free slot is greyed.
        peer.workers[2].ready = false;
        peer.workers[2].reason = "run = off";
        const LandGeometry off = Build({peer});
        EXPECT_NE(Batch(off, WorkerFigure().hat).instances[0].tint[0], WorkerColorsOf("run").hat.x);
        EXPECT_EQ(BoxFor(off, "gibson-worker://b/run/free1")->pick.detail.rfind("Not ready: run = off", 0), 0u);
        // No default worker listed: the first stands for the slot, in the default color still.
        peer.workers = {{"tm", true, "", ""}};
        const LandGeometry lone = Build({peer});
        ASSERT_TRUE(BoxFor(lone, "gibson-worker://b/tm/free1"));
        EXPECT_FLOAT_EQ(Batch(lone, WorkerFigure().hat).instances[0].tint[0], WorkerColorsOf("tm").hat.x);
    }

    TEST(Workers, AnUpdateBeingInstalledStandsAsARedWorkerEvenWithNoWorkers)
    {
        PeerView peer = Peer("b", "Conan", PeerState::Online);
        EXPECT_EQ(Figures(Build({peer})), 0u);
        peer.gen.running = true;
        peer.gen.label = "Updating Gibson (from studio)";
        peer.gen.worker = UpdateWorkerName;
        const LandGeometry updating = Build({peer});
        EXPECT_EQ(Figures(updating), 1u);
        EXPECT_FLOAT_EQ(Batch(updating, WorkerFigure().hat).instances[0].tint[0], WorkerColorsOf(UpdateWorkerName).hat.x);
        EXPECT_GT(WorkerColorsOf(UpdateWorkerName).hat.x, 0.8f);
        EXPECT_LT(WorkerColorsOf(UpdateWorkerName).hat.z, 0.3f);
        PeersPart part;
        part.Set({peer});
        EXPECT_TRUE(part.ChangesOverTime(Context(), 0));
        // Any other job on a computer with no worker list stays as before: no figure.
        peer.gen.worker = "tm";
        EXPECT_EQ(Figures(Build({peer})), 0u);
    }

    TEST(Workers, AJobWithoutProgressStillShowsABusyBar)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"run", true, "", ""}};
        const LandGeometry idle = Build({peer});
        peer.gen.running = true;
        peer.gen.label = "lifter-v3";
        peer.gen.progress = -1;
        peer.gen.worker = "run";
        const LandGeometry busy = Build({peer});
        EXPECT_FALSE(HasLabel(busy, "0%"));
        // The track and the sweeping piece (the door's own bar needs a progress).
        EXPECT_EQ(busy.blocks.size(), idle.blocks.size() + 2);
        // The piece moves with the clock.
        PeersPart part;
        part.Set({peer});
        LandContext context = Context();
        context.now = 0.3f;
        LandGeometry later;
        part.Build(context, later);
        ASSERT_EQ(later.blocks.size(), busy.blocks.size());
        bool moved = false;
        for (size_t i = 0; i < busy.blocks.size(); ++i)
        {
            moved = moved || busy.blocks[i].position[0] != later.blocks[i].position[0];
        }
        EXPECT_TRUE(moved);
    }

    TEST(Workers, TheJobShowsItsProgressAndMoves)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"tm", true, "", "image"}, {"run", true, "", ""}};
        const LandGeometry idle = Build({peer});
        peer.gen.running = true;
        peer.gen.label = "lifter-v3";
        peer.gen.progress = 0.42f;
        peer.gen.elapsed = 600;
        peer.gen.worker = "run";
        const LandGeometry busy = Build({peer});
        // One at a time: the job's figure, and no free slot beside it.
        EXPECT_EQ(Figures(busy), 1u);
        EXPECT_EQ(Count(busy, WorkerFigure().body), 1u);
        EXPECT_EQ(Count(busy, WorkerFigure().boots), 1u);
        EXPECT_TRUE(HasLabel(busy, "42%"));
        // The empty bar and the part done (plus the door's own bar).
        EXPECT_EQ(busy.blocks.size(), idle.blocks.size() + 3);
        const LandBox* job = BoxFor(busy, "gibson-worker://b/run/job1");
        ASSERT_TRUE(job);
        EXPECT_EQ(job->pick.title, "lifter-v3");
        EXPECT_EQ(job->pick.detail.rfind("Working 42% on lifter-v3 · running 10m, about 13m left", 0), 0u) << job->pick.detail;
        EXPECT_FALSE(BoxFor(busy, "gibson-worker://b/run/free1"));
        // In the default worker's yellow, standing.
        EXPECT_FLOAT_EQ(Batch(busy, WorkerFigure().hat).instances[0].tint[0], WorkerColorsOf("run").hat.x);
        EXPECT_GE(Batch(busy, WorkerFigure().hat).instances[0].position[1], IslandScale().padHeight);
        PeersPart part;
        part.Set({peer});
        EXPECT_TRUE(part.ChangesOverTime(Context(), 0));
        EXPECT_EQ(part.MotionAt(Context(), 0), Motion::Heartbeat);

        // Jobs waiting and no room: its hover card says so.
        peer.gen.queued = 3;
        EXPECT_EQ(BoxFor(Build({peer}), "gibson-worker://b/run/job1")->pick.detail.rfind(
                      "Working 42% on lifter-v3 · running 10m, about 13m left · 3 more waiting\nWaiting: Hunyuan runs one job at a time", 0),
            0u);
        peer.gen.queued = 0;

        // Another worker's job: its color and its name under it.
        peer.gen.worker = "tm";
        const LandGeometry tm = Build({peer});
        ASSERT_TRUE(BoxFor(tm, "gibson-worker://b/tm/job1"));
        EXPECT_FLOAT_EQ(Batch(tm, WorkerFigure().hat).instances[0].tint[0], WorkerColorsOf("tm").hat.x);
        EXPECT_TRUE(HasLabel(tm, "tm"));
        EXPECT_NE(BoxFor(tm, "gibson-worker://b/tm/job1")->pick.detail.find("\nMakes: image"), std::string::npos);
        // An older Gibson does not say which worker: the first listed has it.
        peer.gen.worker.clear();
        ASSERT_EQ(PadFigures(peer).size(), 1u);
        EXPECT_EQ(PadFigures(peer)[0].worker, "tm");
    }

    TEST(Workers, EachJobRunningSideBySideHasAFigureOfItsOwnAndFreeSlotsShow)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"tm", true, "", ""}, {"run", true, "", ""}};
        peer.gen.running = true;
        peer.gen.label = "lifter";
        peer.gen.progress = 0.42f;
        peer.gen.elapsed = 600;
        peer.gen.worker = "run";
        peer.gen.limit = 3;
        PeerGenJob render;
        render.running = true;
        render.label = "render";
        render.elapsed = 60;
        render.worker = "tm";
        PeerGenJob bake;
        bake.running = true;
        bake.label = "bake";
        bake.progress = 0.1f;
        bake.elapsed = 30;
        bake.worker = "run";
        peer.otherGen = {render, bake};
        const LandGeometry out = Build({peer});
        // Three jobs, three of three slots: three figures at work, none free.
        EXPECT_EQ(Figures(out), 3u);
        EXPECT_EQ(Count(out, WorkerFigure().body), 3u);
        EXPECT_EQ(FreeJobSlots(peer), 0);
        // Each its own bar, percentage, title and hover card; nothing counted together.
        EXPECT_TRUE(HasLabel(out, "42%"));
        EXPECT_TRUE(HasLabel(out, "10%"));
        EXPECT_EQ(std::count_if(out.labels.begin(), out.labels.end(), [](const LandLabel& l) { return l.text.find("×") != std::string::npos; }), 0);
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/run/job1")->pick.title, "lifter");
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/tm/job2")->pick.title, "render");
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/tm/job2")->pick.detail.rfind("Working on render · running 1m", 0), 0u);
        const LandBox* third = BoxFor(out, "gibson-worker://b/run/job3");
        ASSERT_TRUE(third);
        EXPECT_EQ(third->pick.title, "bake");
        EXPECT_EQ(third->pick.detail.rfind("Working 10% on bake · running 30s", 0), 0u) << third->pick.detail;
        // Colors by type: the two `run` jobs yellow, the `tm` one its own.
        const ModelDrawBatch& hats = Batch(out, WorkerFigure().hat);
        ASSERT_EQ(hats.instances.size(), 3u);
        EXPECT_FLOAT_EQ(hats.instances[0].tint[0], WorkerColorsOf("run").hat.x);
        EXPECT_FLOAT_EQ(hats.instances[1].tint[0], WorkerColorsOf("tm").hat.x);
        EXPECT_FLOAT_EQ(hats.instances[2].tint[0], WorkerColorsOf("run").hat.x);
        // A figure's menu is its own job's.
        const auto figure = FindPadFigure(peer, "gibson-worker://b/tm/job2");
        ASSERT_TRUE(figure);
        ASSERT_TRUE(figure->job);
        EXPECT_EQ(figure->job->label, "render");
        EXPECT_FALSE(FindPadFigure(peer, "gibson-worker://b/tm/job9"));

        // Room for two more: two free slots, in the default color, after the jobs.
        peer.gen.limit = 5;
        const LandGeometry roomy = Build({peer});
        const std::vector<PadFigure> figures = PadFigures(peer);
        ASSERT_EQ(figures.size(), 5u);
        EXPECT_EQ(figures[3].uri, "gibson-worker://b/run/free1");
        EXPECT_EQ(figures[4].uri, "gibson-worker://b/run/free2");
        EXPECT_FALSE(figures[3].job);
        // Four stand; the fifth is counted.
        EXPECT_EQ(Figures(roomy), MaxWorkerFigures);
        EXPECT_TRUE(HasLabel(roomy, "+1"));
        const LandBox* free = BoxFor(roomy, "gibson-worker://b/run/free1");
        ASSERT_TRUE(free);
        EXPECT_EQ(free->pick.detail.rfind("Ready for a job", 0), 0u);
        EXPECT_FLOAT_EQ(Batch(roomy, WorkerFigure().hat).instances[3].tint[0], WorkerColorsOf("run").hat.x);
        // Jobs waiting for what they need while slots are free.
        peer.gen.queued = 2;
        EXPECT_EQ(BoxFor(Build({peer}), "gibson-worker://b/run/free1")->pick.detail.rfind("Ready for a job · 2 waiting for what they need", 0), 0u);
    }

    TEST(Workers, WaitingJobsStandAsOnePileOnTheLeft)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"run", true, "", ""}};
        peer.gen.running = true;
        peer.gen.label = "handles";
        peer.gen.worker = "run";
        peer.gen.limit = 3;
        peer.gen.gpuSlots = 1;
        peer.gen.id = "aaaaaaa1";
        PeerGenJob updating;
        updating.running = true;
        updating.label = "Updating Gibson (from studio)";
        updating.worker = UpdateWorkerName;
        updating.id = "eeeeeee1";
        peer.otherGen = {updating};
        PeerQueuedJob train;
        train.label = "train";
        train.id = "bbbbbbb1";
        train.gpu = true;
        PeerQueuedJob bake;
        bake.label = "bake";
        bake.id = "ccccccc1";
        PeerQueuedJob update;
        update.label = "Updating Gibson";
        update.id = "ddddddd1";
        update.core = true;
        peer.gen.line = {train, bake, update};
        peer.gen.queued = 3;
        const std::vector<WorkerQueue> piles = WorkerQueues(peer);
        ASSERT_EQ(piles.size(), 1u);
        const WorkerQueue& pile = piles.front();
        EXPECT_EQ(pile.uri, "gibson-worker://b/run/job1");
        ASSERT_EQ(pile.jobs.size(), 5u);
        EXPECT_TRUE(pile.jobs[0].running);
        EXPECT_EQ(pile.jobs[0].label, "handles");
        EXPECT_TRUE(pile.jobs[1].running);
        EXPECT_EQ(pile.jobs[1].label, "Updating Gibson (from studio)");
        EXPECT_TRUE(pile.jobs[2].gpu);
        EXPECT_EQ(pile.jobs[2].label, "train");
        EXPECT_EQ(pile.jobs[3].label, "bake");
        EXPECT_TRUE(pile.jobs[4].core);
        EXPECT_EQ(pile.jobs[4].label, "Updating Gibson");
        const LandGeometry out = Build({peer});
        const auto same = [](const float* color, Vec3 want) { return color[0] == want.x && color[1] == want.y && color[2] == want.z; };
        int purple = 0;
        int yellow = 0;
        int orange = 0;
        float brickX = 0;
        for (const BlockInstance& block : out.blocks)
        {
            if (block.scale[1] != QueueBrickHeight)
            {
                continue;
            }
            brickX = block.position[0];
            purple += same(block.color, QueueBrickColor(true, false)) ? 1 : 0;
            yellow += same(block.color, QueueBrickColor(false, false)) ? 1 : 0;
            orange += same(block.color, QueueBrickColor(false, true)) ? 1 : 0;
        }
        EXPECT_EQ(purple, 1);
        EXPECT_EQ(yellow, 1);
        EXPECT_EQ(orange, 1);
        int queues = 0;
        const LandBox* queue = nullptr;
        for (const LandBox& box : out.boxes)
        {
            if (box.pick.title != "Queue")
            {
                continue;
            }
            ++queues;
            queue = &box;
        }
        EXPECT_EQ(queues, 1);
        ASSERT_TRUE(queue);
        EXPECT_EQ(queue->pick.uri, "gibson-worker://b/run/job1");
        EXPECT_NE(queue->pick.detail.find("handles · running"), std::string::npos) << queue->pick.detail;
        EXPECT_NE(queue->pick.detail.find("Updating Gibson (from studio) · running"), std::string::npos) << queue->pick.detail;
        EXPECT_NE(queue->pick.detail.find("train"), std::string::npos) << queue->pick.detail;
        EXPECT_NE(queue->pick.detail.find("bake"), std::string::npos) << queue->pick.detail;
        EXPECT_NE(queue->pick.detail.find("Updating Gibson\n"), std::string::npos) << queue->pick.detail;
        EXPECT_EQ(queue->pick.detail.find("job waiting"), std::string::npos) << queue->pick.detail;
        // On the left of the island, left of the workers, and it does not follow them.
        const Vec3 island = IslandCenter(Context().district, 0, PeerSlots::MaxDoors);
        const float padLeft = island.x - IslandScale().padWidth / 2;
        EXPECT_GT(brickX, padLeft);
        EXPECT_LT(brickX, island.x);
        const LandBox* worker = BoxFor(out, "gibson-worker://b/run/job1");
        ASSERT_TRUE(worker);
        EXPECT_LT(queue->max.x, worker->min.x);
        EXPECT_FLOAT_EQ(queue->min.y, IslandScale().padHeight);
        WorkerRow row;
        row.x = 0;
        row.z = 0.3f;
        row.step = 0.7f;
        row.height = 0.55f;
        row.baseY = IslandScale().padHeight;
        row.bounds = {-1.0f, 2.0f, -1.0f, 2.0f, true};
        const FigurePlacer away = [](const std::string&, float homeX, float homeY, float homeZ, bool, const FigureBounds&) {
            return FigurePose{homeX + 1.5f, homeY + 0.2f, homeZ - 0.8f, 1.0f, true};
        };
        LandGeometry walked;
        BuildWorkers(peer, row, true, 0, 0, true, walked, {}, away, true);
        const auto walkedQueue = std::find_if(walked.boxes.begin(), walked.boxes.end(), [](const LandBox& box) { return box.pick.title == "Queue"; });
        ASSERT_NE(walkedQueue, walked.boxes.end());
        EXPECT_LT((walkedQueue->min.x + walkedQueue->max.x) / 2, row.bounds.minX);
        EXPECT_FLOAT_EQ((walkedQueue->min.z + walkedQueue->max.z) / 2, row.z);
        EXPECT_FLOAT_EQ(walkedQueue->min.y, row.baseY);
        // Only a count, from a computer that did not send titles: yellow bricks, and the running title.
        peer.gen.line.clear();
        peer.gen.queued = 2;
        const LandGeometry counted = Build({peer});
        int plain = 0;
        for (const BlockInstance& block : counted.blocks)
        {
            plain += block.scale[1] == QueueBrickHeight && same(block.color, QueueBrickColor(false, false)) ? 1 : 0;
        }
        EXPECT_EQ(plain, 2);
        const auto countedQueue = std::find_if(counted.boxes.begin(), counted.boxes.end(), [](const LandBox& box) { return box.pick.title == "Queue"; });
        ASSERT_NE(countedQueue, counted.boxes.end());
        EXPECT_NE(countedQueue->pick.detail.find("handles · running"), std::string::npos);
        EXPECT_EQ(countedQueue->pick.detail.find("job waiting"), std::string::npos);
    }

    TEST(Workers, AComputerAwayShowsItsWorkersGrey)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Asleep);
        peer.lastSeen = 1000;
        peer.workers = {{"tm", true, "", ""}};
        const Signals& signals = SignalsFor(true);
        const LandGeometry out = Build({peer});
        const ModelDrawBatch& hats = Batch(out, WorkerFigure().hat);
        EXPECT_FLOAT_EQ(hats.instances[0].tint[0], signals.stone.x);
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/tm/free1")->pick.detail.rfind("Asleep", 0), 0u);
    }

    TEST(Workers, OnlyAFewStandOnAPadAndTheRestAreCounted)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        for (int i = 0; i < 6; ++i)
        {
            peer.workers.push_back({"w" + std::to_string(i), true, "", ""});
        }
        // Workers alone are not figures: one free slot.
        EXPECT_EQ(Figures(Build({peer})), 1u);
        // Six slots free: four stand, two are counted.
        peer.gen.limit = 6;
        const LandGeometry out = Build({peer});
        EXPECT_EQ(Figures(out), MaxWorkerFigures);
        EXPECT_TRUE(HasLabel(out, "+2"));
        // Jobs and free slots are counted together.
        peer.gen.running = true;
        peer.gen.label = "a";
        PeerGenJob other;
        other.running = true;
        other.label = "b";
        peer.otherGen = {other, other};
        EXPECT_EQ(PadFigures(peer).size(), 6u);
        EXPECT_TRUE(HasLabel(Build({peer}), "+2"));
    }

    TEST(Workers, ThisComputersWorkersStandOnTheLeftOfItsPadWithTheirLog)
    {
        PeerView self = Peer("a", "Me", PeerState::Online, true);
        self.workers = {{"run", true, "", "run"}};
        self.gen.running = true;
        self.gen.label = "train";
        self.gen.worker = "run";
        self.gen.key = "k3x9a0b2c4d1";
        self.gen.lines = {"epoch 3", "loss 0.12"};
        const LandGeometry out = Build({self});
        EXPECT_EQ(Figures(out), 1u);
        // Known by its job's key, so Stop the Job stops that one.
        const LandBox* run = BoxFor(out, "gibson-worker://a/run/k3x9a0b2c4d1");
        ASSERT_TRUE(run);
        const District district = Context().district;
        const Vec3 center = LocalStationCenter(district);
        EXPECT_LT(run->max.x, center.x);
        EXPECT_GT(run->min.z, center.z);
        EXPECT_LT(run->max.z, StationFrontEdge(center, LocalScale().padDepth));
        EXPECT_FLOAT_EQ(run->min.y, LocalScale().padHeight);
        EXPECT_NE(run->pick.detail.find("\n  epoch 3\n  loss 0.12"), std::string::npos) << run->pick.detail;
        // No workers (generation off, or an older Gibson): no figures.
        EXPECT_EQ(Figures(Build({Peer("a", "Me", PeerState::Online, true)})), 0u);
    }

    TEST(Workers, AHoveredWorkerComesOutOfItsHatAndGoesBackIn)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"tm", true, "", ""}, {"run", true, "", ""}};
        peer.gen.limit = 2;
        PeersPart part;
        part.Set({peer});
        LandContext context = Context();
        auto build = [&](float now) {
            context.now = now;
            LandGeometry out;
            part.Build(context, out);
            return out;
        };
        const std::string first = "gibson-worker://b/run/free1";
        const std::string second = "gibson-worker://b/run/free2";
        const float lying = Batch(build(0), WorkerFigure().hat).instances[0].position[1];
        EXPECT_EQ(Count(build(0), WorkerFigure().body), 0u);

        part.SetHoveredWorker(first, 10);
        EXPECT_TRUE(part.ChangesOverTime(context, 10.1f));
        EXPECT_EQ(part.MotionAt(context, 10.1f), Motion::Smooth);
        // Popping up: past standing for a moment, then standing.
        EXPECT_GT(part.Raised(first, 10.3f), 1.0f);
        EXPECT_FLOAT_EQ(part.Raised(first, 11), 1.0f);
        const LandGeometry up = build(11);
        EXPECT_EQ(Count(up, WorkerFigure().body), 1u);
        const ModelDrawBatch& hats = Batch(up, WorkerFigure().hat);
        EXPECT_FLOAT_EQ(hats.instances[0].position[1], IslandScale().padHeight);
        EXPECT_FLOAT_EQ(hats.instances[1].position[1], lying);
        EXPECT_FALSE(part.ChangesOverTime(context, 11));

        // The pointer moves to the other: the first sinks back from where it was, the other rises.
        part.SetHoveredWorker(second, 12);
        EXPECT_FLOAT_EQ(part.Raised(first, 12), 1.0f);
        EXPECT_FLOAT_EQ(part.Raised(first, 13), 0.0f);
        EXPECT_FLOAT_EQ(part.Raised(second, 13), 1.0f);
        part.SetHoveredWorker("", 14);
        EXPECT_EQ(Count(build(15), WorkerFigure().body), 0u);
        EXPECT_EQ(part.MotionAt(context, 15), Motion::None);
    }
}
