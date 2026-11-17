#pragma once

// A computer's generation workers as figures in a row on its pad (see
// WorkerFigure): busy with the job (standing and bobbing, a progress bar over
// its head), or else only its hat on the floor: idle, greyed when not ready,
// grey while the computer is away.
// Each answers to hover with what it does and to right-click with its menu
// (gibson-worker://<fingerprint>/<worker>).

#include "LandParts.h"
#include "Peer.h"

#include <functional>
#include <string>

namespace Gibson
{
    // Figures shown on one pad; past that a "+N" label says how many more.
    inline constexpr size_t MaxWorkerFigures = 4;

    // Where the row stands: its first figure at (x, z), each next one `step`
    // along +x, each figure `height` tall, standing on `baseY`.
    struct WorkerRow
    {
        float x{};
        float z{};
        float step{};
        float height{};
        float baseY{};
    };

    // Whether the worker at `index` has the running job: the one it names, or
    // the first when the computer does not say (an older Gibson).
    bool WorkerBusy(const PeerView& peer, size_t index);
    // Whether any figure of `peer` moves.
    bool AnyWorkerBusy(const PeerView& peer);

    std::string MakeWorkerUri(const std::string& fingerprint, const std::string& worker);

    // `raised` says how far each figure (by its uri) is lifted out of its hat (see AddWorkerFigure).
    void BuildWorkers(const PeerView& peer, const WorkerRow& row, bool lit, float now, double wallNow, bool dark, LandGeometry& out,
        const std::function<float(const std::string& uri)>& raised = {});
}
