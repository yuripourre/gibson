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
        // gen-dispatch's built-in worker: the word is not a name worth painting on the pad.
        constexpr const char* DefaultWorkerName = "run";
    }

    bool WorkerBusy(const PeerView& peer, size_t index)
    {
        if (!peer.gen.running || index >= peer.workers.size())
        {
            return false;
        }
        if (peer.gen.worker.empty())
        {
            return index == 0;
        }
        return peer.workers[index].name == peer.gen.worker;
    }

    bool AnyWorkerBusy(const PeerView& peer)
    {
        const size_t shown = std::min(peer.workers.size(), MaxWorkerFigures);
        for (size_t i = 0; i < shown; ++i)
        {
            if (WorkerBusy(peer, i))
            {
                return true;
            }
        }
        return false;
    }

    std::string MakeWorkerUri(const std::string& fingerprint, const std::string& worker)
    {
        return WorkerScheme + fingerprint + "/" + worker;
    }

    void BuildWorkers(const PeerView& peer, const WorkerRow& row, bool lit, float now, double wallNow, bool dark, LandGeometry& out,
        const std::function<float(const std::string& uri)>& raised)
    {
        const Palette& palette = PaletteFor(dark);
        const Signals& signals = SignalsFor(dark);
        const size_t shown = std::min(peer.workers.size(), MaxWorkerFigures);
        const float h = row.height;
        for (size_t i = 0; i < shown; ++i)
        {
            const PeerWorker& worker = peer.workers[i];
            const float x = row.x + static_cast<float>(i) * row.step;
            const bool busy = lit && WorkerBusy(peer, i);
            const WorkerPose pose = !lit ? WorkerPose::Away : busy ? WorkerPose::Busy : worker.ready ? WorkerPose::Idle : WorkerPose::NotReady;
            const std::string uri = MakeWorkerUri(peer.fingerprint, worker.name);
            AddWorkerFigure(out, x, row.baseY, row.z, h, WorkerHatColor(peer.name, i), pose, now, signals, raised ? raised(uri) : 0);
            if (worker.name != DefaultWorkerName)
            {
                out.labels.push_back(PadLabel(worker.name, x, row.z + h * LabelGap, h * LabelHeight, lit ? palette.subtext : signals.stone * 1.6f));
            }
            if (busy && peer.gen.progress >= 0)
            {
                const float y = row.baseY + h * BarLift;
                const float width = h * BarWidth;
                const float done = width * std::clamp(peer.gen.progress, 0.0f, 1.0f);
                out.blocks.push_back(Block(x, y, row.z, width, h * BarHeight, h * BarDepth, signals.stone));
                if (done > 0)
                {
                    // Left-aligned, a hair in front of the empty bar.
                    out.blocks.push_back(Lit(Block(x - width / 2 + done / 2, y, row.z + h * BarDepth * 0.1f, done, h * BarHeight * 1.05f, h * BarDepth * 1.1f, signals.ok),
                        BarGlow));
                }
                LandLabel percent{std::to_string(static_cast<int>(peer.gen.progress * PercentScale)) + "%", x, row.z, h * LabelHeight, signals.ok, 1};
                percent.upright = true;
                percent.y = row.baseY + h * PercentLift;
                out.labels.push_back(percent);
            }
            const float top = row.baseY + h * WorkerFigureTop(pose);
            // The job's name while this worker has it; the computer and worker otherwise.
            const std::string title = busy && !peer.gen.label.empty() ? peer.gen.label : peer.name + " · " + worker.name;
            out.boxes.push_back({{x - h * PickHalf, row.baseY, row.z - h * PickHalf}, {x + h * PickHalf, top, row.z + h * PickHalf},
                {title, WorkerDetail(peer, worker, busy, wallNow), {x, top, row.z}, 0, uri}});
        }
        if (peer.workers.size() > shown)
        {
            const float x = row.x + static_cast<float>(shown) * row.step;
            out.labels.push_back(PadLabel("+" + std::to_string(peer.workers.size() - shown), x, row.z, h * LabelHeight, palette.subtext));
        }
    }
}
