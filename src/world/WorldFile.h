#pragma once

// world.ini: one "[object <id>]" group per object. The common keys (type,
// name, target, model, x, z) are read and written here; each kind adds its
// own, and any key nobody knows is kept in the object's properties.

#include "WorldObject.h"
#include "kinds/ObjectKindRegistry.h"

#include <string>
#include <vector>

namespace Gibson
{
    class WorldFile
    {
    public:
        WorldFile(std::string path, const ObjectKindRegistry& kinds)
            : m_path{std::move(path)}
            , m_kinds{kinds}
        {
        }

        // The file's text; false when there is none.
        bool Read(std::string& data) const;
        // Writes the text, making the folder if needed.
        void Write(const std::string& data) const;

        // False when `data` is not an ini file.
        bool Parse(const std::string& data, std::vector<WorldObject>& objects) const;
        std::string Serialize(const std::vector<WorldObject>& objects) const;

    private:
        std::string m_path;
        const ObjectKindRegistry& m_kinds;
    };
}
