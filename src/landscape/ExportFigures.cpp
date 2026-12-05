// Writes the service robot and the worker out of the meshes they used to be
// built from, as vertex-colored glTF. Run from the source tree:
//   build/gibson-export-figures data
// Gibson reads the files back through data/icons/workers/figure/figure.ini and
// data/icons/services/figure/figure.ini, and does not build the meshes itself.

#include "FigureBuild.h"
#include "GltfParser.h"

#include <glib.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    float SrgbToLinear(float srgb)
    {
        const double c = std::clamp(static_cast<double>(srgb), 0.0, 1.0);
        const double linear = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        return static_cast<float>(linear);
    }

    std::string Num(float value)
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.8g", static_cast<double>(value));
        return buf;
    }

    void Pad(std::string& bytes, char fill)
    {
        const size_t extra = (4 - bytes.size() % 4) % 4;
        bytes.append(extra, fill);
    }

    bool WriteGlb(const std::string& path, const Gibson::ModelMesh& mesh, const std::string& name)
    {
        const size_t count = mesh.vertices.size();
        const size_t indexCount = mesh.indices.size();
        std::string pos(count * 12, '\0');
        std::string nrm(count * 12, '\0');
        std::string col(count * 16, '\0');
        std::string idx(indexCount * 4, '\0');
        float minP[3] = {1e30f, 1e30f, 1e30f};
        float maxP[3] = {-1e30f, -1e30f, -1e30f};
        for (size_t i = 0; i < count; ++i)
        {
            const Gibson::ModelVertex& vertex = mesh.vertices[i];
            float position[3] = {vertex.position[0], vertex.position[1], vertex.position[2]};
            float normal[3] = {vertex.normal[0], vertex.normal[1], vertex.normal[2]};
            float color[4] = {SrgbToLinear(vertex.color[0]), SrgbToLinear(vertex.color[1]), SrgbToLinear(vertex.color[2]), 1.0f};
            std::memcpy(pos.data() + i * 12, position, 12);
            std::memcpy(nrm.data() + i * 12, normal, 12);
            std::memcpy(col.data() + i * 16, color, 16);
            for (int axis = 0; axis < 3; ++axis)
            {
                minP[axis] = std::min(minP[axis], position[axis]);
                maxP[axis] = std::max(maxP[axis], position[axis]);
            }
        }
        for (size_t i = 0; i < indexCount; ++i)
        {
            const uint32_t index = mesh.indices[i];
            std::memcpy(idx.data() + i * 4, &index, 4);
        }
        const std::string blobs[] = {pos, nrm, col, idx};
        const int targets[] = {34962, 34962, 34962, 34963};
        std::string binary;
        std::string views;
        int offset = 0;
        for (int i = 0; i < 4; ++i)
        {
            if (!views.empty())
            {
                views += ',';
            }
            views += "{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) + ",\"byteLength\":" + std::to_string(blobs[i].size()) +
                     ",\"target\":" + std::to_string(targets[i]) + "}";
            binary += blobs[i];
            offset += static_cast<int>(blobs[i].size());
        }
        const std::string json = std::string("{\"asset\":{\"version\":\"2.0\",\"generator\":\"gibson-export-figures\"},\"scene\":0,") +
                                 "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"name\":\"" + name + "\"}]," +
                                 "\"meshes\":[{\"name\":\"" + name + "\",\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"COLOR_0\":2},\"indices\":3,\"mode\":4}]}]," +
                                 "\"accessors\":[" +
                                 "{\"bufferView\":0,\"componentType\":5126,\"count\":" + std::to_string(count) + ",\"type\":\"VEC3\",\"min\":[" + Num(minP[0]) + "," + Num(minP[1]) + "," + Num(minP[2]) + "],\"max\":[" + Num(maxP[0]) + "," + Num(maxP[1]) + "," + Num(maxP[2]) + "]}," +
                                 "{\"bufferView\":1,\"componentType\":5126,\"count\":" + std::to_string(count) + ",\"type\":\"VEC3\"}," +
                                 "{\"bufferView\":2,\"componentType\":5126,\"count\":" + std::to_string(count) + ",\"type\":\"VEC4\"}," +
                                 "{\"bufferView\":3,\"componentType\":5125,\"count\":" + std::to_string(indexCount) + ",\"type\":\"SCALAR\"}]," +
                                 "\"bufferViews\":[" + views + "],\"buffers\":[{\"byteLength\":" + std::to_string(binary.size()) + "}]}";
        std::string jsonChunk = json;
        Pad(jsonChunk, ' ');
        const uint32_t jsonLength = static_cast<uint32_t>(jsonChunk.size());
        Pad(binary, '\0');
        const uint32_t binLength = static_cast<uint32_t>(binary.size());
        const uint32_t total = 12 + 8 + jsonLength + 8 + binLength;
        std::string file(total, '\0');
        const uint32_t header[] = {0x46546C67u, 2u, total, jsonLength, 0x4E4F534Au};
        std::memcpy(file.data(), header, sizeof(header));
        std::memcpy(file.data() + sizeof(header), jsonChunk.data(), jsonChunk.size());
        const uint32_t binHeader[] = {binLength, 0x004E4942u};
        const size_t binAt = sizeof(header) + jsonChunk.size();
        std::memcpy(file.data() + binAt, binHeader, sizeof(binHeader));
        std::memcpy(file.data() + binAt + sizeof(binHeader), binary.data(), binary.size());
        if (!g_file_set_contents(path.c_str(), file.data(), static_cast<gssize>(file.size()), nullptr))
        {
            std::cerr << "cannot write " << path << std::endl;
            return false;
        }

        g_autofree char* back = nullptr;
        gsize length = 0;
        if (!g_file_get_contents(path.c_str(), &back, &length, nullptr))
        {
            std::cerr << "cannot read " << path << std::endl;
            return false;
        }
        const auto parsed = Gibson::ParseGltf({reinterpret_cast<const uint8_t*>(back), length}, path, {});
        if (!parsed || parsed->vertices.size() != count || parsed->indices.size() != indexCount)
        {
            std::cerr << path << " did not read back" << std::endl;
            return false;
        }
        for (size_t i = 0; i < count; ++i)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                // The loader multiplies by the node's matrix, so a round trip is not bit-exact.
                if (std::fabs(parsed->vertices[i].position[axis] - mesh.vertices[i].position[axis]) > 1e-5f ||
                    std::fabs(parsed->vertices[i].normal[axis] - mesh.vertices[i].normal[axis]) > 1e-4f)
                {
                    std::cerr << path << " drifted at " << i << std::endl;
                    return false;
                }
                if (std::fabs(parsed->vertices[i].color[axis] - mesh.vertices[i].color[axis]) > 2e-4f)
                {
                    std::cerr << path << " color drifted" << std::endl;
                    return false;
                }
            }
        }
        std::cout << path << ": " << count << " vertices, " << indexCount / 3 << " triangles" << std::endl;
        return true;
    }

    bool WritePart(const std::string& path, const std::shared_ptr<const Gibson::ModelMesh>& mesh, const std::string& name)
    {
        if (!mesh || mesh->vertices.empty() || mesh->indices.size() % 3 != 0)
        {
            std::cerr << name << " is empty" << std::endl;
            return false;
        }
        return WriteGlb(path, *mesh, name);
    }
}

int main(int argc, char** argv)
{
    const std::string root = argc > 1 ? argv[1] : "data";
    const Gibson::ServiceFigureMeshes service = Gibson::MakeServiceFigureMeshes();
    const Gibson::WorkerFigureMeshes worker = Gibson::MakeWorkerFigureMeshes();
    const std::string serviceDir = root + "/icons/services/figure/";
    const std::string workerDir = root + "/icons/workers/figure/";
    const bool ok = WritePart(serviceDir + "figure-body.glb", service.body, "body") && WritePart(serviceDir + "figure-helmet.glb", service.helmet, "helmet") &&
                    WritePart(serviceDir + "figure-trim.glb", service.helmetTrim, "trim") && WritePart(serviceDir + "figure-boots.glb", service.boots, "boots") &&
                    WritePart(serviceDir + "figure-lamp.glb", service.lamp, "lamp") && WritePart(workerDir + "figure-body.glb", worker.body, "body") &&
                    WritePart(workerDir + "figure-boots.glb", worker.boots, "boots") && WritePart(workerDir + "figure-hat.glb", worker.hat, "hat") &&
                    WritePart(workerDir + "figure-mark.glb", worker.mark, "mark");
    return ok ? 0 : 1;
}
