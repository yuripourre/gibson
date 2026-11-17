#pragma once

// A system service as a small round nurse: a big head on a squat body with
// stubby arms, big shiny eyes, rosy cheeks and a smile, round boots, and a
// nurse cap with a cross on its band. The body and the boots are tinted per
// service. The cross carries the status. A disabled service, or one that is
// not running, is gray all over, cross included. Nothing hangs under the
// body. Meshes are made once in code, the way the worker figures are.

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
        // The face with the color taken out, for a nurse drawn gray.
        std::shared_ptr<const ModelMesh> faceGray;
        std::shared_ptr<const ModelMesh> boots;
        std::shared_ptr<const ModelMesh> cap;
        std::shared_ptr<const ModelMesh> cross;
    };

    // A disabled service, or one that is not running, is this gray all over.
    inline constexpr Vec3 NurseGray{0.62f, 0.62f, 0.62f};

    // Built on first use. Stands on y=0, facing +z, about one unit tall.
    const ServiceFigureMeshes& ServiceFigure();

    // A color from the service's name: the same name is always the same color.
    Vec3 ServiceBodyColor(const std::string& name);

    // One figure at (x, y, z), `height` tall. `body` tints the body and the boots,
    // `cross` the cross on the cap (the service's status). `gray` replaces both,
    // and the face and the cap, with NurseGray. `detail` is the hover card.
    void AddServiceFigure(LandGeometry& out, float x, float y, float z, float height, Vec3 body, Vec3 cross, bool gray, bool dark, const std::string& name,
        const std::string& detail);
}
