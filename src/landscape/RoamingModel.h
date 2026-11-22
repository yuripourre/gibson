#pragma once

// A service's model that may walk off its spot (a port's plate, a terminal's
// roof) and wander the scene like the service and worker figures, coming
// home again when roaming stops or is recalled (FigureWalk).

#include "FigureWalk.h"
#include "LandParts.h"

#include <memory>
#include <string>

namespace Gibson
{
    // How a model may walk: who places it (none: it stays home), the clock
    // for its walking bob, and the rectangle of floor it keeps to (unset: anywhere).
    struct ModelRoam
    {
        FigurePlacer place;
        float now{};
        FigureBounds bounds{};
    };

    // `model` at `home` (its feet), `scale` times its size, in `tint`,
    // facing the front. When `mobile` and `roam` has a placer it walks, as
    // the figure `id`, and faces its way. Its shadow goes with it, and away
    // from home it carries its own hover box with `pick`. Returns whether it
    // is away, so the home's own box can leave it out.
    bool AddRoamingModel(LandGeometry& out, const std::shared_ptr<const ModelMesh>& model, const std::string& id, Vec3 home, float scale, Vec3 tint,
        bool mobile, const ModelRoam& roam, const LandPick& pick);
}
