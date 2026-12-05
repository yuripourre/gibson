#pragma once

// Figures, read from ini files under the icons folders (data/icons, then the
// user's). A later file with the same id replaces an earlier one, so a file
// in ~/.config/gibson/icons/ stands in for a shipped one. The meshes are not
// refitted: they share one space, y up, standing on y=0, facing +z. The
// pictures on a service robot's helmet come from the services folders
// (data/services, then the user's): every ini there that names units or a prefix.

#include "ModelMesh.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    struct FigureSpec
    {
        std::string id;
        // Resolved paths, by the key in the file (body, helmet, hat, ...).
        std::map<std::string, std::string> files;
        // brim, sink, top and the other numbers, when the file sets them.
        std::map<std::string, float> numbers;
    };

    // `relative` is under an icons folder: workers/figure/figure.ini, or
    // services/figure/figure.ini.
    // The last folder that has it wins. A relative path inside is resolved
    // against the data folders; an absolute path, or one that starts with ~/, is kept.
    FigureSpec LoadFigureSpec(const std::string& relative);

    // A picture for a systemd unit name. `units` is an exact name (crond);
    // `prefix` is a name that continues with '-' or '_' (nvidia-powerd).
    struct HatRule
    {
        std::string id;
        std::string icon;
        std::vector<std::string> units;
        std::string prefix;
    };

    // Every services/*.ini that names units or a prefix. Later folders replace the same id.
    std::vector<HatRule> LoadHatRules();

    // The model at `path`, in the file's own coordinates (not fitted to a plate).
    // Null when it cannot be read.
    std::shared_ptr<const ModelMesh> LoadFigureMesh(const std::string& path);
}
