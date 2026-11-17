#pragma once

// A generation worker as a small figure on a computer's pad: at work, a round
// dark body with a pale face plate and two big eyes, stubby boots, and a hard
// hat with a brim, a stripe and a plus on its front; otherwise only its hat,
// lying on the floor. Meshes made once in code: the body and the plus (drawn
// as they are), and the hat and the boots (tinted by the worker's color).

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

    // Built on first use; about one unit tall, standing on y=0, facing +z.
    const WorkerFigureMeshes& WorkerFigure();

    // The hat color of the `index`th worker on `computer`: each computer goes
    // through the colors in an order of its own, so its workers differ from
    // one another and the order is the same every time.
    Vec3 WorkerHatColor(const std::string& computer, size_t index);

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
    // hat on the floor, 1 shows it standing.
    void AddWorkerFigure(LandGeometry& out, float x, float y, float z, float height, Vec3 hat, WorkerPose pose, float now, const Signals& signals,
        float raised = 0);

    // How far a busy figure bobs, as a fraction of its height.
    inline constexpr float WorkerBob = 0.06f;
}
