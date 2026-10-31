#include "IsModelFile.h"

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        bool ExtIs(std::string_view name, std::string_view ext)
        {
            if (name.size() < ext.size() + 1)
            {
                return false;
            }
            const size_t dot = name.rfind('.');
            if (dot == std::string_view::npos)
            {
                return false;
            }
            const std::string_view found = name.substr(dot + 1);
            if (found.size() != ext.size())
            {
                return false;
            }
            return std::equal(found.begin(), found.end(), ext.begin(), ext.end(),
                [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
        }
    }

    bool IsModelFile(std::string_view name)
    {
        return ExtIs(name, "glb") || ExtIs(name, "gltf") || ExtIs(name, "obj") || ExtIs(name, "stl");
    }
}
