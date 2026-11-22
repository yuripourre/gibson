#include "MeshCache.h"

#include "MeshLimits.h"

#include <cmath>
#include <cstring>

namespace Gibson
{
    namespace
    {
        // Position, normal and color: nine floats a vertex.
        constexpr size_t VertexBytes = 9 * 4;

        void WriteU32(std::vector<uint8_t>& out, uint32_t v)
        {
            out.push_back(static_cast<uint8_t>(v));
            out.push_back(static_cast<uint8_t>(v >> 8));
            out.push_back(static_cast<uint8_t>(v >> 16));
            out.push_back(static_cast<uint8_t>(v >> 24));
        }

        bool ReadU32(const uint8_t*& p, const uint8_t* end, uint32_t& v)
        {
            if (p + 4 > end)
            {
                return false;
            }
            v = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
                (static_cast<uint32_t>(p[3]) << 24);
            p += 4;
            return true;
        }

        void WriteF32(std::vector<uint8_t>& out, float v)
        {
            uint32_t bits = 0;
            std::memcpy(&bits, &v, sizeof(v));
            WriteU32(out, bits);
        }

        bool ReadF32(const uint8_t*& p, const uint8_t* end, float& v)
        {
            uint32_t bits = 0;
            if (!ReadU32(p, end, bits))
            {
                return false;
            }
            std::memcpy(&v, &bits, sizeof(v));
            return true;
        }
    }

    std::vector<uint8_t> EncodeMesh(const ModelMesh& mesh)
    {
        std::vector<uint8_t> out;
        out.insert(out.end(), MeshCacheMagic, MeshCacheMagic + 4);
        WriteU32(out, MeshCacheVersion);
        out.push_back(mesh.colored ? 1 : 0);
        WriteF32(out, mesh.size.x);
        WriteF32(out, mesh.size.y);
        WriteF32(out, mesh.size.z);
        WriteU32(out, static_cast<uint32_t>(mesh.vertices.size()));
        WriteU32(out, static_cast<uint32_t>(mesh.indices.size()));
        for (const ModelVertex& v : mesh.vertices)
        {
            for (float c : v.position)
            {
                WriteF32(out, c);
            }
            for (float c : v.normal)
            {
                WriteF32(out, c);
            }
            for (float c : v.color)
            {
                WriteF32(out, c);
            }
        }
        for (uint32_t idx : mesh.indices)
        {
            WriteU32(out, idx);
        }
        return out;
    }

    std::optional<ModelMesh> DecodeMesh(const std::vector<uint8_t>& data)
    {
        if (data.size() < 4 + 4 + 1 + 12 + 8)
        {
            return std::nullopt;
        }
        if (std::memcmp(data.data(), MeshCacheMagic, 4) != 0)
        {
            return std::nullopt;
        }
        const uint8_t* p = data.data() + 4;
        const uint8_t* end = data.data() + data.size();
        uint32_t version = 0;
        if (!ReadU32(p, end, version) || version != MeshCacheVersion)
        {
            return std::nullopt;
        }
        ModelMesh mesh;
        if (p >= end)
        {
            return std::nullopt;
        }
        mesh.colored = *p++ != 0;
        if (!ReadF32(p, end, mesh.size.x) || !ReadF32(p, end, mesh.size.y) || !ReadF32(p, end, mesh.size.z))
        {
            return std::nullopt;
        }
        // A mesh may come from another computer: what it claims must be there,
        // and fit what a model may be, before anything is allocated for it.
        for (float extent : {mesh.size.x, mesh.size.y, mesh.size.z})
        {
            if (!std::isfinite(extent) || extent < 0)
            {
                return std::nullopt;
            }
        }
        uint32_t vCount = 0;
        uint32_t iCount = 0;
        if (!ReadU32(p, end, vCount) || !ReadU32(p, end, iCount))
        {
            return std::nullopt;
        }
        const size_t left = static_cast<size_t>(end - p);
        if (iCount % 3 != 0 || iCount / 3 > MaxModelTriangles || static_cast<uint64_t>(vCount) * VertexBytes + static_cast<uint64_t>(iCount) * 4 != left)
        {
            return std::nullopt;
        }
        mesh.vertices.resize(vCount);
        for (ModelVertex& v : mesh.vertices)
        {
            for (int k = 0; k < 3; ++k)
            {
                if (!ReadF32(p, end, v.position[k]))
                {
                    return std::nullopt;
                }
            }
            for (int k = 0; k < 3; ++k)
            {
                if (!ReadF32(p, end, v.normal[k]))
                {
                    return std::nullopt;
                }
            }
            for (int k = 0; k < 3; ++k)
            {
                if (!ReadF32(p, end, v.color[k]))
                {
                    return std::nullopt;
                }
            }
        }
        mesh.indices.resize(iCount);
        for (uint32_t& idx : mesh.indices)
        {
            if (!ReadU32(p, end, idx) || idx >= vCount)
            {
                return std::nullopt;
            }
        }
        for (const ModelVertex& v : mesh.vertices)
        {
            for (int k = 0; k < 3; ++k)
            {
                if (!std::isfinite(v.position[k]) || !std::isfinite(v.normal[k]) || !std::isfinite(v.color[k]))
                {
                    return std::nullopt;
                }
            }
        }
        return mesh;
    }
}
