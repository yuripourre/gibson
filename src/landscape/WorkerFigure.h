#pragma once

// A generation worker as a small figure on a computer's pad: at work, a round
// dark body with a pale face plate and two big eyes, stubby boots, and a hard
// hat with a brim, a stripe and a plus on its front; otherwise only its hat,
// lying on the floor. The meshes are files named by data/icons/workers/figure/figure.ini,
// read once: the body (drawn as it is), the hat and the boots (tinted by the
// worker's color) and the plus (tinted by its cross color).

#include "LandParts.h"
#include "ModelMesh.h"

#include <memory>
#include <string>

namespace Gibson
{
    struct WorkerFigureMeshes
    {
        std::shared_ptr<const ModelMesh> body;
        std::shared_ptr<const ModelMesh> boots;
        std::shared_ptr<const ModelMesh> hat;
        std::shared_ptr<const ModelMesh> mark;
    };

    // Read on first use from the figure file; about one unit tall, standing on y=0, facing +z.
    const WorkerFigureMeshes& WorkerFigure();

    // gen-dispatch's built-in worker: the one any job may land on.
    inline constexpr const char* DefaultWorkerName = "run";

    // A worker type's colors: its hat (and boots), and the plus on the hat.
    struct WorkerColors
    {
        Vec3 hat;
        Vec3 cross;
    };
    // The default worker's figures are yellow with a green plus; every other
    // worker's take one of a few other hues (never yellow, green, violet or
    // orange), picked by its name, the same everywhere and every time, with a
    // dark plus. With `gpu` (the job holds a GPU slot, or the free slot is one)
    // any worker's is violet with a dark plus; the update being installed stays red.
    WorkerColors WorkerColorsOf(const std::string& worker, bool gpu = false);

    enum class WorkerPose
    {
        Idle,
        Busy,
        NotReady,
        // Its computer is asleep, off or out of reach.
        Away,
    };

    // How tall a figure in `pose` stands, as a fraction of its full height:
    // all of it at work, its hat alone otherwise.
    float WorkerFigureTop(WorkerPose pose);

    // Puts a figure standing at (x, y, z), `height` tall when at work, into
    // `out` (model instances and a shadow). `now` (seconds) moves a busy one.
    // `raised` (0..1, a little past 1 while it pops up) lifts a worker that is
    // not at work out from under its hat, as when it is hovered: 0 leaves the
    // hat on the floor, 1 shows it standing. `yaw` turns it about the vertical axis (see ModelInstance).
    void AddWorkerFigure(LandGeometry& out, float x, float y, float z, float height, const WorkerColors& colors, WorkerPose pose, float now,
        const Signals& signals, float raised = 0, float yaw = 0, float held = 0);

    // How far a busy figure bobs, as a fraction of its height.
    inline constexpr float WorkerBob = 0.06f;
}
