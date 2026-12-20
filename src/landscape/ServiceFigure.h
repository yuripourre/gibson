#pragma once

// A system service as a little robot: the generation worker's round dark
// body and face (the pale plate, two big eyes) under a helmet that comes
// down to its eyes, with pale bolts for ears and short legs into round
// boots. The helmet and the boots are tinted per service. The lamp on the
// helmet's front carries the status. A disabled service, or one that is not
// running, is gray all over but for the lamp; one that is not running is only
// its helmet, lying on the floor, as an idle worker is only its hat. The
// meshes are files named by data/icons/services/figure/figure.ini, read once.

#include "LandParts.h"
#include "ModelMesh.h"

#include <memory>
#include <string>

namespace Gibson
{
    struct ServiceFigureMeshes
    {
        // The body, face, ears and legs, and the boots' dark openings.
        std::shared_ptr<const ModelMesh> body;
        // The same with the color taken out, for a robot drawn gray.
        std::shared_ptr<const ModelMesh> bodyGray;
        std::shared_ptr<const ModelMesh> helmet;
        // The helmet's untinted parts, in shades of gray: its dark inside and
        // the lamp's rim.
        std::shared_ptr<const ModelMesh> helmetTrim;
        std::shared_ptr<const ModelMesh> boots;
        std::shared_ptr<const ModelMesh> lamp;
    };

    // A disabled service, or one that is not running, is this gray all over.
    inline constexpr Vec3 ServiceGray{0.62f, 0.62f, 0.62f};

    // Read on first use from the figure file. Stands on y=0, facing +z, about one unit tall.
    const ServiceFigureMeshes& ServiceFigure();

    // A color from the service's name: the same name is always the same color.
    Vec3 ServiceBodyColor(const std::string& name);

    // One figure at (x, y, z), `height` tall. `color` tints the helmet and the
    // boots, `status` the lamp. `gray` replaces the color, and the body's,
    // with ServiceGray; the lamp keeps its status. `resting` leaves only the helmet, lying on its rim on the
    // floor. `detail` is the hover card.
    void AddServiceFigure(LandGeometry& out, float x, float y, float z, float height, Vec3 color, Vec3 status, bool gray, bool resting, bool dark,
        const std::string& name, const std::string& detail, float yaw = 0, float lift = 0);

    // The picture this service wears on its hat, as a file: only a service with
    // a known name whose picture exists. Empty otherwise.
    std::string ServiceHatIcon(const std::string& name);

    // How far below where it stands the helmet lies when resting, as a fraction of the figure's height.
    float ServiceHelmetSink();
}
