#include "ParseModel.h"

#include "GltfParser.h"
#include "IsModelFile.h"
#include "MeshFit.h"
#include "MeshSimplify.h"
#include "StlParser.h"

#include <cstring>

namespace Gibson
{
    namespace
    {
        std::string_view Extension(std::string_view name)
        {
            const size_t dot = name.rfind('.');
            if (dot == std::string_view::npos)
            {
                return {};
            }
            return name.substr(dot + 1);
        }

        bool ExtEq(std::string_view ext, const char* lit)
        {
            if (ext.size() != std::strlen(lit))
            {
                return false;
            }
            for (size_t i = 0; i < ext.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(ext[i])) != lit[i])
                {
                    return false;
                }
            }
            return true;
        }
    }

    std::optional<ModelMesh> ParseModelBytes(std::span<const uint8_t> data, std::string_view fileName, ReadSiblingFn readSibling)
    {
        const std::string_view ext = Extension(fileName);
        if (ExtEq(ext, "stl"))
        {
            return ParseStl(data, true);
        }
        if (ExtEq(ext, "obj"))
        {
            return ParseObj(data, readSibling);
        }
        if (ExtEq(ext, "glb") || ExtEq(ext, "gltf"))
        {
            return ParseGltf(data, fileName, readSibling);
        }
        return std::nullopt;
    }

    std::optional<ModelMesh> PrepareModel(ModelMesh mesh)
    {
        if (mesh.vertices.empty())
        {
            return std::nullopt;
        }
        FitModelMesh(mesh);
        SimplifyModelMesh(mesh);
        return mesh;
    }
}
