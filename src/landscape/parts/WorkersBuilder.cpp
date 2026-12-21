#include "WorkersBuilder.h"

#include "PeerText.h"
#include "Station.h"
#include "Theme.h"
#include "WorkerFigure.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // Relative to the figure's height.
        constexpr float LabelGap = 0.95f;
        constexpr float LabelHeight = 0.24f;
        constexpr float BarLift = 1.18f;
        constexpr float BarWidth = 0.95f;
        constexpr float BarHeight = 0.07f;
        constexpr float BarDepth = 0.08f;
        constexpr float PercentLift = 1.45f;
        constexpr float PickHalf = 0.45f;
        constexpr float BarGlow = 0.6f;
        // A job that reports no progress: a short glowing piece sweeps along the bar, this fraction of its width, this many times a second.
        constexpr float SweepShare = 0.3f;
        constexpr float SweepHertz = 0.7f;

        const PeerWorker* WorkerNamed(const PeerView& peer, const std::string& name)
        {
            const auto found = std::find_if(peer.workers.begin(), peer.workers.end(), [&](const PeerWorker& w) { return w.name == name; });
            return found == peer.workers.end() ? nullptr : &*found;
        }

        // What a free slot stands for: the default worker when listed, else the first.
        const PeerWorker& SlotWorker(const PeerView& peer)
        {
            const PeerWorker* standard = WorkerNamed(peer, DefaultWorkerName);
            return standard ? *standard : peer.workers.front();
        }
    }

    int FreeJobSlots(const PeerView& peer)
    {
        // An older Gibson does not say: one at a time.
        const int limit = std::max(1, peer.gen.limit);
        return std::max(0, limit - static_cast<int>(RunningGenJobs(peer).size()));
    }

    std::vector<PadFigure> PadFigures(const PeerView& peer)
    {
        std::vector<PadFigure> figures;
        auto running = RunningGenJobs(peer);
        // A computer with no workers still shows the update it is installing, and nothing else.
        if (peer.workers.empty())
        {
            std::erase_if(running, [](const PeerGenJob* job) { return job->worker != UpdateWorkerName; });
        }
        const bool sending = peer.transfer.running;
        if (peer.workers.empty() && running.empty() && !sending)
        {
            return figures;
        }
        int other = 0;
        for (const PeerGenJob* job : running)
        {
            PadFigure figure;
            figure.job = job;
            figure.worker = !job->worker.empty() ? job->worker : peer.workers.empty() ? std::string(DefaultWorkerName) : peer.workers.front().name;
            // This computer's own job by its key, so its menu stops that one; another's by its place.
            const std::string name = peer.self && !job->key.empty() ? job->key : "job" + std::to_string(++other);
            figure.uri = MakeWorkerUri(peer.fingerprint, figure.worker, name);
            figure.gpu = job->gpu;
            figures.push_back(std::move(figure));
        }
        if (sending)
        {
            // A file on its way is a job too: a figure at work with its bar, on the island's own menu.
            PadFigure figure;
            figure.job = &peer.transfer;
            figure.worker = TransferWorkerName;
            figure.uri = std::string(ShareScheme) + peer.fingerprint;
            figures.push_back(std::move(figure));
        }
        if (peer.workers.empty())
        {
            return figures;
        }
        // The GPU slots no job holds come first among the free ones, so they stand
        // even when the row is cut short.
        const int free = FreeJobSlots(peer);
        const int gpuBusy = static_cast<int>(std::count_if(running.begin(), running.end(), [](const PeerGenJob* job) { return job->gpu; }));
        const int freeGpu = std::clamp(peer.gen.gpuSlots - gpuBusy, 0, free);
        const std::string slot = SlotWorker(peer).name;
        for (int i = 1; i <= free; ++i)
        {
            figures.push_back({nullptr, slot, MakeWorkerUri(peer.fingerprint, slot, "free" + std::to_string(i)), i <= freeGpu});
        }
        return figures;
    }

    std::optional<PadFigure> FindPadFigure(const PeerView& peer, const std::string& uri)
    {
        for (PadFigure& figure : PadFigures(peer))
        {
            if (figure.uri == uri)
            {
                return figure;
            }
        }
        return std::nullopt;
    }

    bool AnyWorkerBusy(const PeerView& peer)
    {
        if (!peer.workers.empty())
        {
            return peer.gen.running || peer.transfer.running;
        }
        if (peer.transfer.running)
        {
            return true;
        }
        const auto jobs = RunningGenJobs(peer);
        return std::any_of(jobs.begin(), jobs.end(), [](const PeerGenJob* job) { return job->worker == UpdateWorkerName; });
    }

    Vec3 QueueBrickColor(bool gpu, bool core)
    {
        constexpr Vec3 Core = Hex(0xf07a2a);
        constexpr Vec3 Gpu = Hex(0xa86bff);
        constexpr Vec3 Task = Hex(0xffd84a);
        if (core)
        {
            return Core;
        }
        return gpu ? Gpu : Task;
    }

    Vec3 FileBrickColor()
    {
        constexpr Vec3 File = Hex(0x34d3e6);
        return File;
    }

    namespace
    {
        QueueBrick BrickOf(const PeerGenJob& job, bool gpu, bool core)
        {
            QueueBrick brick;
            brick.label = job.label;
            brick.id = job.id;
            brick.gpu = gpu;
            brick.core = core;
            brick.running = true;
            return brick;
        }

        bool HasBricks(const WorkerQueue& pile)
        {
            if (pile.extra > 0)
            {
                return true;
            }
            return std::any_of(pile.jobs.begin(), pile.jobs.end(), [](const QueueBrick& job) { return !job.running; });
        }
    }

    std::vector<WorkerQueue> WorkerQueues(const PeerView& peer)
    {
        const std::vector<PadFigure> figures = PadFigures(peer);
        const size_t shown = std::min(figures.size(), MaxWorkerFigures);
        const bool jobsWaiting = shown > 0 && (!peer.gen.line.empty() || peer.gen.queued > 0);
        const bool filesWaiting = peer.queued > 0;
        if (!jobsWaiting && !filesWaiting)
        {
            return {};
        }
        WorkerQueue pile;
        // A computer with no figure has its door's menu on the pile.
        pile.uri = shown > 0 ? figures.front().uri : std::string(ShareScheme) + peer.fingerprint;
        const auto addFiles = [&] {
            // The drops behind the one moving, in the order they go: the names it has, then as many nameless ones as are left.
            for (int i = 0; i < peer.queued; ++i)
            {
                QueueBrick brick;
                brick.file = true;
                brick.label = static_cast<size_t>(i) < peer.waiting.size() ? peer.waiting[static_cast<size_t>(i)] : std::string("A file drop");
                pile.jobs.push_back(std::move(brick));
            }
        };
        if (!jobsWaiting)
        {
            addFiles();
            return {std::move(pile)};
        }
        for (size_t i = 0; i < shown; ++i)
        {
            const PadFigure& figure = figures[i];
            if (figure.job == nullptr)
            {
                continue;
            }
            if (pile.jobs.empty())
            {
                pile.uri = figure.uri;
            }
            pile.jobs.push_back(BrickOf(*figure.job, figure.gpu, figure.worker == UpdateWorkerName));
        }
        if (peer.gen.line.empty())
        {
            pile.extra = peer.gen.queued;
            addFiles();
            return {std::move(pile)};
        }
        for (const PeerQueuedJob& job : peer.gen.line)
        {
            QueueBrick brick;
            brick.label = job.label;
            brick.id = job.id;
            brick.gpu = job.gpu;
            brick.core = job.core;
            pile.jobs.push_back(std::move(brick));
        }
        pile.extra = std::max(0, peer.gen.queued - static_cast<int>(peer.gen.line.size()));
        addFiles();
        return HasBricks(pile) ? std::vector<WorkerQueue>{std::move(pile)} : std::vector<WorkerQueue>{};
    }

    namespace
    {
        constexpr float BrickWidth = 0.28f;
        constexpr float BrickDepth = 0.16f;
        constexpr float BrickGap = 0.012f;
        constexpr float BrickGlow = 0.22f;
        // The pile stands just left of where figures walk, still on the pad's deck.
        constexpr float QueueWalkGap = 0.06f;
        constexpr float QueueLeftOfRoam = BrickWidth / 2 + QueueWalkGap;

        std::string JobTitle(const QueueBrick& job)
        {
            if (job.file)
            {
                return job.label;
            }
            if (!job.label.empty())
            {
                return job.label;
            }
            return job.id.empty() ? std::string("A job") : job.id;
        }

        // Every job by its title: the ones running, then the ones waiting, oldest first.
        std::string QueueText(const WorkerQueue& pile)
        {
            std::string text;
            for (const QueueBrick& job : pile.jobs)
            {
                std::string title = JobTitle(job);
                if (job.running)
                {
                    title += " · running";
                }
                else if (job.file)
                {
                    title += " · waiting to send";
                }
                text += (text.empty() ? std::string() : "\n") + title;
            }
            return text + "\nRight-click for more";
        }

        void DrawQueue(const WorkerQueue& pile, float x, float baseY, float z, bool lit, const Signals& signals, LandGeometry& out)
        {
            std::vector<Vec3> colors;
            for (const QueueBrick& job : pile.jobs)
            {
                if (!job.running && !job.file)
                {
                    colors.push_back(QueueBrickColor(job.gpu, job.core));
                }
            }
            // Jobs with no title yet come before the files, in the plain job color.
            for (int i = 0; i < pile.extra && colors.size() < MaxQueueBricks; ++i)
            {
                colors.push_back(QueueBrickColor(false, false));
            }
            // The file drops stand on the same pile in a color of their own.
            for (const QueueBrick& job : pile.jobs)
            {
                if (job.file)
                {
                    colors.push_back(FileBrickColor());
                }
            }
            if (colors.size() > MaxQueueBricks)
            {
                colors.resize(MaxQueueBricks);
            }
            if (colors.empty())
            {
                return;
            }
            const float step = QueueBrickHeight + BrickGap;
            const Vec3 away = signals.stone;
            for (size_t i = 0; i < colors.size(); ++i)
            {
                const float y = baseY + QueueBrickHeight / 2 + static_cast<float>(i) * step;
                out.blocks.push_back(Lit(Block(x, y, z, BrickWidth, QueueBrickHeight, BrickDepth, lit ? colors[i] : away), lit ? BrickGlow : 0));
            }
            const float top = baseY + static_cast<float>(colors.size()) * step;
            out.boxes.push_back({{x - BrickWidth / 2, baseY, z - BrickDepth / 2}, {x + BrickWidth / 2, top, z + BrickDepth / 2},
                {"Queue", QueueText(pile), {x, top, z}, 0, pile.uri}});
        }

        // One pile, on the left of the pad. Figures walk; this place does not.
        void DrawQueues(const std::vector<WorkerQueue>& queues, const WorkerRow& row, bool lit, const Signals& signals, LandGeometry& out)
        {
            if (queues.empty())
            {
                return;
            }
            const float x = row.bounds.set ? row.bounds.minX - QueueLeftOfRoam : row.x;
            DrawQueue(queues.front(), x, row.baseY, row.z, lit, signals, out);
        }
    }

    std::string MakeWorkerUri(const std::string& fingerprint, const std::string& worker, const std::string& figure)
    {
        return WorkerScheme + fingerprint + "/" + worker + (figure.empty() ? std::string() : "/" + figure);
    }

    void BuildWorkers(const PeerView& peer, const WorkerRow& row, bool lit, float now, double wallNow, bool dark, LandGeometry& out,
        const std::function<float(const std::string& uri)>& raised, const FigurePlacer& place, bool standing)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const std::vector<PadFigure> figures = PadFigures(peer);
        const std::vector<WorkerQueue> queues = WorkerQueues(peer);
        const size_t shown = std::min(figures.size(), MaxWorkerFigures);
        const float h = row.height;
        for (size_t i = 0; i < shown; ++i)
        {
            const PadFigure& figure = figures[i];
            const PeerGenJob* job = figure.job;
            const PeerWorker* worker = WorkerNamed(peer, figure.worker);
            const bool ready = worker == nullptr || worker->ready;
            float x = row.x + static_cast<float>(i) * row.step;
            float z = row.z;
            float baseY = row.baseY;
            float yaw = 0;
            float lift = 0;
            const bool busy = lit && job != nullptr;
            if (place)
            {
                // Every figure of a computer in reach is up and about, at work or not, but on its pad.
                const FigurePose pose = place(figure.uri, x, row.baseY, row.z, lit, row.bounds);
                x = pose.x;
                z = pose.z;
                baseY = pose.y;
                yaw = pose.yaw;
                lift = pose.lift;
            }
            const WorkerPose pose = !lit ? WorkerPose::Away : busy ? WorkerPose::Busy : ready ? WorkerPose::Idle : WorkerPose::NotReady;
            AddWorkerFigure(out, x, baseY, z, h, WorkerColorsOf(figure.worker, figure.gpu), pose, now, signals, std::max(raised ? raised(figure.uri) : 0.0f, standing && lit ? 1.0f : 0.0f), yaw, lift);
            // A job's worker, when it is not the default one (a free slot is anyone's).
            if (job != nullptr && figure.worker != DefaultWorkerName)
            {
                out.labels.push_back(PadLabel(figure.worker, x, z + h * LabelGap, h * LabelHeight, lit ? palette.subtext : signals.stone * 1.6f));
            }
            if (busy && job->progress >= 0)
            {
                const float y = baseY + h * BarLift;
                const float width = h * BarWidth;
                const float done = width * std::clamp(job->progress, 0.0f, 1.0f);
                out.blocks.push_back(Block(x, y, z, width, h * BarHeight, h * BarDepth, signals.stone));
                if (done > 0)
                {
                    // Left-aligned, a hair in front of the empty bar.
                    out.blocks.push_back(Lit(Block(x - width / 2 + done / 2, y, z + h * BarDepth * 0.1f, done, h * BarHeight * 1.05f, h * BarDepth * 1.1f, signals.ok),
                        BarGlow));
                }
                LandLabel percent{std::to_string(static_cast<int>(job->progress * PercentScale)) + "%", x, z, h * LabelHeight, signals.ok, 1};
                percent.upright = true;
                percent.y = baseY + h * PercentLift;
                out.labels.push_back(percent);
            }
            else if (busy)
            {
                // No progress to show: the bar still says the worker is at work.
                const float y = baseY + h * BarLift;
                const float width = h * BarWidth;
                const float piece = width * SweepShare;
                const float reach = (width - piece) / 2;
                const float at = x + reach * std::sin(now * 2 * Pi * SweepHertz);
                out.blocks.push_back(Block(x, y, z, width, h * BarHeight, h * BarDepth, signals.stone));
                out.blocks.push_back(Lit(Block(at, y, z + h * BarDepth * 0.1f, piece, h * BarHeight * 1.05f, h * BarDepth * 1.1f, signals.ok), BarGlow));
            }
            const float top = baseY + h * WorkerFigureTop(pose);
            // The job's label while it runs; the computer and what the figure is otherwise.
            const std::string title = job != nullptr && !job->label.empty() ? job->label
                                      : job != nullptr                     ? peer.name + " · " + figure.worker
                                      : figure.gpu                         ? peer.name + " · free GPU slot"
                                                                           : peer.name + " · free slot";
            out.boxes.push_back({{x - h * PickHalf, baseY, z - h * PickHalf}, {x + h * PickHalf, top, z + h * PickHalf},
                {title, WorkerDetail(peer, worker, job, wallNow), {x, top, z}, 0, figure.uri, {}, figure.uri}});
        }
        DrawQueues(queues, row, lit, signals, out);
        if (figures.size() > shown)
        {
            const float x = row.x + static_cast<float>(shown) * row.step;
            out.labels.push_back(PadLabel("+" + std::to_string(figures.size() - shown), x, row.z, h * LabelHeight, palette.subtext));
        }
    }
}
