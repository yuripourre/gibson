#pragma once

// The 3D models services stand on their port plates (ServiceSpec::model),
// read, fitted and simplified on first use and then kept: a manifest's model
// is the same file for as long as Gibson runs.

#include "ModelMesh.h"

#include <memory>
#include <string>

namespace Gibson
{
    // The model in the file at `path`, or null when it cannot be read or
    // parsed (also remembered, so a bad file is tried once).
    std::shared_ptr<const ModelMesh> ServiceModel(const std::string& path);
}
