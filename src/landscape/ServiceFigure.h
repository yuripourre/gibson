#pragma once

// A system service as a small round nurse: a big head on a squat body with
// stubby arms, big shiny eyes, rosy cheeks and a smile, round boots, and a
// nurse cap with a red cross on its band. The body and the boots are tinted
// per service. The status badge pinned to the cap's band is a block, so its
// color (the service's status) is part of what decides a redraw. Nothing hangs
// under the body. Meshes are made once in code, the way the worker figures are.

#include "LandParts.h"
#include "ModelMesh.h"

#include <memory>
#include <string>

namespace Gibson
{
    struct ServiceFigureMeshes
    {
        std::shared_ptr<const ModelMesh> body;
        std::shared_ptr<const ModelMesh> face;
        std::shared_ptr<const ModelMesh> boots;
        std::shared_ptr<const ModelMesh> cap;
        std::shared_ptr<const ModelMesh> cross;
    };

    // Built on first use. Stands on y=0, facing +z, about one unit tall.
    const ServiceFigureMeshes& ServiceFigure();

    // A color from the service's name: the same name is always the same color.
    Vec3 ServiceBodyColor(const std::string& name);

    // One figure at (x, y, z), `height` tall. `body` tints the body and the boots,
    // `panel` and `glow` are the cap's side panel (its status). `detail` is the hover card.
    void AddServiceFigure(LandGeometry& out, float x, float y, float z, float height, Vec3 body, Vec3 panel, float glow, bool dark, const std::string& name,
        const std::string& detail);
}
