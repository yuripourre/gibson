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

    TEST(Workers, EachComputerHasItsOwnOrderOfHatColors)
    {
        const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        // The same computer and place, the same hat, every time.
        EXPECT_TRUE(same(WorkerHatColor("Hunyuan", 2), WorkerHatColor("Hunyuan", 2)));
        // The workers on one computer all differ, as far as the colors go.
        constexpr size_t Colors = 8;
        for (size_t i = 0; i < Colors; ++i)
        {
            for (size_t j = i + 1; j < Colors; ++j)
            {
                EXPECT_FALSE(same(WorkerHatColor("Hunyuan", i), WorkerHatColor("Hunyuan", j))) << i << " " << j;
            }
        }
        // Then the order repeats.
        EXPECT_TRUE(same(WorkerHatColor("Hunyuan", 0), WorkerHatColor("Hunyuan", Colors)));
        // Other computers go through them in other orders.
        size_t differing = 0;
        for (const char* name : {"chubby", "fedora", "laptop", "tower", "pi"})
        {
            for (size_t i = 0; i < 3; ++i)
            {
                if (!same(WorkerHatColor("Hunyuan", i), WorkerHatColor(name, i)))
                {
                    ++differing;
                    break;
                }
            }
        }
        EXPECT_GE(differing, 4u);
    }

    TEST(Workers, EachWorkerStandsOnItsComputersIslandAndAnswersToHover)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"tm", true, "", "image,video"}, {"moddern", false, "model missing", ""}, {"run", true, "", "run"}};
        const LandGeometry out = Build({peer});
        EXPECT_EQ(Figures(out), 3u);
        // Nobody at work: hats with their plus, no bodies.
        EXPECT_EQ(Count(out, WorkerFigure().mark), 3u);
        EXPECT_EQ(Count(out, WorkerFigure().body), 0u);
        EXPECT_TRUE(HasLabel(out, "tm"));
        EXPECT_FALSE(HasLabel(out, "run"));
        const LandBox* tm = BoxFor(out, "gibson-worker://b/tm");
        ASSERT_TRUE(tm);
        EXPECT_EQ(tm->pick.title, "Hunyuan · tm");
        EXPECT_EQ(tm->pick.detail, "Ready\nMakes: image,video\nRight-click for more");
        const LandBox* moddern = BoxFor(out, "gibson-worker://b/moddern");
        ASSERT_TRUE(moddern);
        EXPECT_EQ(moddern->pick.detail.rfind("Not ready: model missing", 0), 0u) << moddern->pick.detail;
        // On the island's pad, in front of its pieces.
        const Vec3 island = IslandCenter(Context().district, 0, PeersPart::MaxDoors);
        EXPECT_GT(tm->min.z, island.z);
        EXPECT_LT(tm->max.z, IslandFrontEdge(island));
        EXPECT_FLOAT_EQ(tm->min.y, IslandScale().padHeight);
        // Nothing moves while every worker is idle.
        PeersPart part;
        part.Set({peer});
        EXPECT_FALSE(part.ChangesOverTime(Context(), 0));
    }

    TEST(Workers, TheWorkerWithTheJobShowsItsProgressAndMoves)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        peer.workers = {{"tm", true, "", ""}, {"run", true, "", ""}};
        const LandGeometry idle = Build({peer});
        peer.gen.running = true;
        peer.gen.label = "lifter-v3";
        peer.gen.progress = 0.42f;
        peer.gen.elapsed = 600;
        peer.gen.worker = "run";
        const LandGeometry busy = Build({peer});
        EXPECT_TRUE(HasLabel(busy, "42%"));
        // The empty bar and the part done (plus the door's own bar).
        EXPECT_EQ(busy.blocks.size(), idle.blocks.size() + 3);
        const LandBox* run = BoxFor(busy, "gibson-worker://b/run");
        ASSERT_TRUE(run);
        EXPECT_EQ(run->pick.title, "lifter-v3");
        EXPECT_EQ(run->pick.detail.rfind("Working 42% on lifter-v3 · running 10m, about 13m left", 0), 0u) << run->pick.detail;
        EXPECT_EQ(BoxFor(busy, "gibson-worker://b/tm")->pick.title, "Hunyuan · tm");
        EXPECT_EQ(BoxFor(busy, "gibson-worker://b/tm")->pick.detail.rfind("Waiting: Hunyuan runs one job at a time", 0), 0u);
        // With detached jobs in line behind it.
        peer.gen.queued = 3;
        EXPECT_EQ(BoxFor(Build({peer}), "gibson-worker://b/run")->pick.title, "lifter-v3");
        EXPECT_EQ(BoxFor(Build({peer}), "gibson-worker://b/run")->pick.detail.rfind("Working 42% on lifter-v3 · running 10m, about 13m left · 3 more waiting", 0), 0u);
        peer.gen.queued = 0;
        // Only the worker at work stands there whole; the other is its hat, lying on the pad.
        EXPECT_EQ(Count(busy, WorkerFigure().body), 1u);
        EXPECT_EQ(Count(busy, WorkerFigure().boots), 1u);
        const ModelDrawBatch& hats = Batch(busy, WorkerFigure().hat);
        ASSERT_EQ(hats.instances.size(), 2u);
        EXPECT_LT(hats.instances[0].position[1], IslandScale().padHeight);
        EXPECT_GE(hats.instances[1].position[1], IslandScale().padHeight);
        EXPECT_GT(BoxFor(busy, "gibson-worker://b/run")->max.y, BoxFor(busy, "gibson-worker://b/tm")->max.y);
        PeersPart part;
        part.Set({peer});
        EXPECT_TRUE(part.ChangesOverTime(Context(), 0));
        EXPECT_EQ(part.MotionAt(Context(), 0), Motion::Heartbeat);

        // An older Gibson does not say which worker: the first one has it.
        peer.gen.worker.clear();
        EXPECT_TRUE(WorkerBusy(peer, 0));
        EXPECT_FALSE(WorkerBusy(peer, 1));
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
        EXPECT_EQ(BoxFor(out, "gibson-worker://b/tm")->pick.detail.rfind("Asleep", 0), 0u);
    }

    TEST(Workers, OnlyAFewStandOnAPadAndTheRestAreCounted)
    {
        PeerView peer = Peer("b", "Hunyuan", PeerState::Online);
        for (int i = 0; i < 6; ++i)
        {
            peer.workers.push_back({"w" + std::to_string(i), true, "", ""});
        }
        const LandGeometry out = Build({peer});
        EXPECT_EQ(Figures(out), MaxWorkerFigures);
        EXPECT_TRUE(HasLabel(out, "+2"));
    }

    TEST(Workers, ThisComputersWorkersStandOnTheLeftOfItsPadWithTheirLog)
    {
        PeerView self = Peer("a", "Me", PeerState::Online, true);
        self.workers = {{"run", true, "", "run"}};
        self.gen.running = true;
        self.gen.label = "train";
        self.gen.worker = "run";
        self.gen.lines = {"epoch 3", "loss 0.12"};
        const LandGeometry out = Build({self});
        EXPECT_EQ(Figures(out), 1u);
        const LandBox* run = BoxFor(out, "gibson-worker://a/run");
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
        PeersPart part;
        part.Set({peer});
        LandContext context = Context();
        auto build = [&](float now) {
            context.now = now;
            LandGeometry out;
            part.Build(context, out);
            return out;
        };
        const float lying = Batch(build(0), WorkerFigure().hat).instances[0].position[1];
        EXPECT_EQ(Count(build(0), WorkerFigure().body), 0u);

        part.SetHoveredWorker("gibson-worker://b/tm", 10);
        EXPECT_TRUE(part.ChangesOverTime(context, 10.1f));
        EXPECT_EQ(part.MotionAt(context, 10.1f), Motion::Smooth);
        // Popping up: past standing for a moment, then standing.
        EXPECT_GT(part.Raised("gibson-worker://b/tm", 10.3f), 1.0f);
        EXPECT_FLOAT_EQ(part.Raised("gibson-worker://b/tm", 11), 1.0f);
        const LandGeometry up = build(11);
        EXPECT_EQ(Count(up, WorkerFigure().body), 1u);
        const ModelDrawBatch& hats = Batch(up, WorkerFigure().hat);
        EXPECT_FLOAT_EQ(hats.instances[0].position[1], IslandScale().padHeight);
        EXPECT_FLOAT_EQ(hats.instances[1].position[1], lying);
        EXPECT_FALSE(part.ChangesOverTime(context, 11));

        // The pointer moves to the other: the first sinks back from where it was, the other rises.
        part.SetHoveredWorker("gibson-worker://b/run", 12);
        EXPECT_FLOAT_EQ(part.Raised("gibson-worker://b/tm", 12), 1.0f);
        EXPECT_FLOAT_EQ(part.Raised("gibson-worker://b/tm", 13), 0.0f);
        EXPECT_FLOAT_EQ(part.Raised("gibson-worker://b/run", 13), 1.0f);
        part.SetHoveredWorker("", 14);
        EXPECT_EQ(Count(build(15), WorkerFigure().body), 0u);
        EXPECT_EQ(part.MotionAt(context, 15), Motion::None);
    }
}
