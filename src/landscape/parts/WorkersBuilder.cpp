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
        if (peer.workers.empty())
        {
            return figures;
        }
        int other = 0;
        for (const PeerGenJob* job : RunningGenJobs(peer))
        {
            PadFigure figure;
            figure.job = job;
            figure.worker = job->worker.empty() ? peer.workers.front().name : job->worker;
            // This computer's own job by its key, so its menu stops that one; another's by its place.
            const std::string name = peer.self && !job->key.empty() ? job->key : "job" + std::to_string(++other);
            figure.uri = MakeWorkerUri(peer.fingerprint, figure.worker, name);
            figures.push_back(std::move(figure));
        }
        const std::string slot = SlotWorker(peer).name;
        for (int i = 1; i <= FreeJobSlots(peer); ++i)
        {
            figures.push_back({nullptr, slot, MakeWorkerUri(peer.fingerprint, slot, "free" + std::to_string(i))});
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
        return peer.gen.running && !peer.workers.empty();
    }

    std::string MakeWorkerUri(const std::string& fingerprint, const std::string& worker, const std::string& figure)
    {
        return WorkerScheme + fingerprint + "/" + worker + (figure.empty() ? std::string() : "/" + figure);
    }

    void BuildWorkers(const PeerView& peer, const WorkerRow& row, bool lit, float now, double wallNow, bool dark, LandGeometry& out,
        const std::function<float(const std::string& uri)>& raised)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const std::vector<PadFigure> figures = PadFigures(peer);
        const size_t shown = std::min(figures.size(), MaxWorkerFigures);
        const float h = row.height;
        for (size_t i = 0; i < shown; ++i)
        {
            const PadFigure& figure = figures[i];
            const PeerGenJob* job = figure.job;
            const PeerWorker* worker = WorkerNamed(peer, figure.worker);
            const bool ready = worker == nullptr || worker->ready;
            const float x = row.x + static_cast<float>(i) * row.step;
            const bool busy = lit && job != nullptr;
            const WorkerPose pose = !lit ? WorkerPose::Away : busy ? WorkerPose::Busy : ready ? WorkerPose::Idle : WorkerPose::NotReady;
            AddWorkerFigure(out, x, row.baseY, row.z, h, WorkerColorsOf(figure.worker), pose, now, signals, raised ? raised(figure.uri) : 0);
            // A job's worker, when it is not the default one (a free slot is anyone's).
            if (job != nullptr && figure.worker != DefaultWorkerName)
            {
                out.labels.push_back(PadLabel(figure.worker, x, row.z + h * LabelGap, h * LabelHeight, lit ? palette.subtext : signals.stone * 1.6f));
            }
            if (busy && job->progress >= 0)
            {
                const float y = row.baseY + h * BarLift;
                const float width = h * BarWidth;
                const float done = width * std::clamp(job->progress, 0.0f, 1.0f);
                out.blocks.push_back(Block(x, y, row.z, width, h * BarHeight, h * BarDepth, signals.stone));
                if (done > 0)
                {
                    // Left-aligned, a hair in front of the empty bar.
                    out.blocks.push_back(Lit(Block(x - width / 2 + done / 2, y, row.z + h * BarDepth * 0.1f, done, h * BarHeight * 1.05f, h * BarDepth * 1.1f, signals.ok),
                        BarGlow));
                }
                LandLabel percent{std::to_string(static_cast<int>(job->progress * PercentScale)) + "%", x, row.z, h * LabelHeight, signals.ok, 1};
                percent.upright = true;
                percent.y = row.baseY + h * PercentLift;
                out.labels.push_back(percent);
            }
            const float top = row.baseY + h * WorkerFigureTop(pose);
            // The job's label while it runs; the computer and what the figure is otherwise.
            const std::string title = job != nullptr && !job->label.empty() ? job->label
                                      : job != nullptr                     ? peer.name + " · " + figure.worker
                                                                           : peer.name + " · free slot";
            out.boxes.push_back({{x - h * PickHalf, row.baseY, row.z - h * PickHalf}, {x + h * PickHalf, top, row.z + h * PickHalf},
                {title, WorkerDetail(peer, worker, job, wallNow), {x, top, row.z}, 0, figure.uri}});
        }
        if (figures.size() > shown)
        {
            const float x = row.x + static_cast<float>(shown) * row.step;
            out.labels.push_back(PadLabel("+" + std::to_string(figures.size() - shown), x, row.z, h * LabelHeight, palette.subtext));
        }
    }
}
