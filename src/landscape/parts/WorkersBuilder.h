#pragma once

// A computer's generation jobs as figures in a row on its pad (see
// WorkerFigure): one busy figure per running job (standing and bobbing, its
// own progress bar and percentage over its head, its label as title, its own
// hover card and menu), then one idle figure per free job slot (gen-jobs less
// the jobs running; one for a computer that says no limit): only its hat on
// the floor, greyed when the default worker is not ready, grey while the
// computer is away. A figure's colors are its worker type's
// (WorkerColorsOf): a free slot takes the default worker's, since any job
// may land there. A job holding a GPU slot, and each free GPU slot
// ([gen-resources] gpu, first among the free ones), is violet instead.
// A computer that lists no workers has no figures.
// Each answers to hover with what it does and to right-click with its menu
// (gibson-worker://<fingerprint>/<worker>/<figure>).
// Jobs waiting stand as one pile of thin bricks on the left of the pad, and it
// stays there while the figures walk. A brick is purple when the job needs a
// GPU, orange when it is Gibson's own (the update, usually), yellow otherwise.
// Hovering the pile lists each waiting title and the jobs running now.
// Right-click stops a job or takes one out of the line.

#include "FigureWalk.h"
#include "LandParts.h"
#include "Peer.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Figures shown on one pad; past that a "+N" label says how many more.
    inline constexpr size_t MaxWorkerFigures = 4;
    // Bricks in the pile; the hover lists any past these.
    inline constexpr size_t MaxQueueBricks = 8;
    // How tall one brick is.
    inline constexpr float QueueBrickHeight = 0.04f;

    // Purple when the job needs a GPU, orange when it is Gibson's own, yellow otherwise.
    Vec3 QueueBrickColor(bool gpu, bool core);

    // Where the row stands: its first figure at (x, z), each next one `step`
    // along +x, each figure `height` tall, standing on `baseY`.
    struct WorkerRow
    {
        float x{};
        float z{};
        float step{};
        float height{};
        float baseY{};
        // Where its figures may roam: their pad.
        FigureBounds bounds{};
    };

    // One figure on a pad: a running job, or a free job slot.
    struct PadFigure
    {
        // The job it has (pointing into the PeerView); null for a free slot.
        const PeerGenJob* job{};
        // The worker type it stands for: the job's (the first listed when the
        // job has not said, as an older Gibson's do not); for a free slot the
        // default worker when listed, else the first.
        std::string worker;
        std::string uri;
        // Its job holds a GPU slot, or it is a free GPU slot: a violet hat.
        bool gpu{};
    };

    // Every figure of `peer`: its running jobs, oldest first, then its free
    // slots. None when it lists no workers (generation off, or an older Gibson).
    std::vector<PadFigure> PadFigures(const PeerView& peer);
    // The figure `uri` names, if `peer` has it now.
    std::optional<PadFigure> FindPadFigure(const PeerView& peer, const std::string& uri);
    // How many jobs it could take now beside those running.
    int FreeJobSlots(const PeerView& peer);
    // Whether any figure of `peer` moves.
    bool AnyWorkerBusy(const PeerView& peer);

    // One title in a pile's hover: a job running now, or one waiting.
    struct QueueBrick
    {
        std::string label;
        // A detached job's id; empty when it cannot be cancelled from here.
        std::string id;
        bool gpu{};
        bool core{};
        bool running{};
        // A file drop waiting to be sent to that computer, not a job.
        bool file{};
    };

    // The one pile on a pad. `jobs` lists what is running first, then what is
    // waiting (the bricks, oldest first). `extra` is waiting jobs with no title
    // yet. `uri` is a figure's, so a right-click on the pile opens that menu.
    struct WorkerQueue
    {
        std::string uri;
        std::vector<QueueBrick> jobs;
        int extra{};
    };

    // The color of the brick of a file drop waiting to be sent.
    Vec3 FileBrickColor();

    // The pad's queue, when anything is waiting: its jobs, then the file drops
    // waiting to be sent to it, in bricks of their own color. One pile, or none.
    std::vector<WorkerQueue> WorkerQueues(const PeerView& peer);

    // `figure` tells a computer's figures apart: a job's key on this computer,
    // "job1", "job2"... on others, "free1"... for free slots.
    std::string MakeWorkerUri(const std::string& fingerprint, const std::string& worker, const std::string& figure = {});

    // `raised` says how far each figure (by its uri) is lifted out of its hat (see AddWorkerFigure).
    // `place` (when given) says where each figure walks now, by its uri, within the row's bounds; one on a computer out of reach stays in the row.
    // `standing` (figures are roaming) has every figure of a computer in reach on its feet, at work or not.
    void BuildWorkers(const PeerView& peer, const WorkerRow& row, bool lit, float now, double wallNow, bool dark, LandGeometry& out,
        const std::function<float(const std::string& uri)>& raised = {}, const FigurePlacer& place = {}, bool standing = false);
}
