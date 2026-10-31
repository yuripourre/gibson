#include "GltfParser.h"

#include <cstring>
#include <string>
#include <vector>

#define CGLTF_IMPLEMENTATION
#include "../../third_party/cgltf/cgltf.h"

namespace Gibson
{
    namespace
    {
        void TransformPoint(const float m[16], float x, float y, float z, float out[3])
        {
            out[0] = m[0] * x + m[4] * y + m[8] * z + m[12];
            out[1] = m[1] * x + m[5] * y + m[9] * z + m[13];
            out[2] = m[2] * x + m[6] * y + m[10] * z + m[14];
        }

        void AppendMesh(cgltf_mesh* mesh, const float* transform, ModelMesh& out)
        {
            for (cgltf_size p = 0; p < mesh->primitives_count; ++p)
            {
                const cgltf_primitive& prim = mesh->primitives[p];
                float baseColor[3] = {1, 1, 1};
                if (prim.material && prim.material->has_pbr_metallic_roughness)
                {
                    const float* c = prim.material->pbr_metallic_roughness.base_color_factor;
                    baseColor[0] = c[0];
                    baseColor[1] = c[1];
                    baseColor[2] = c[2];
                }
                cgltf_accessor* posAcc = nullptr;
                cgltf_accessor* nrmAcc = nullptr;
                cgltf_accessor* colAcc = nullptr;
                cgltf_accessor* idxAcc = prim.indices;
                for (cgltf_size a = 0; a < prim.attributes_count; ++a)
                {
                    if (prim.attributes[a].type == cgltf_attribute_type_position)
                    {
                        posAcc = prim.attributes[a].data;
                    }
                    else if (prim.attributes[a].type == cgltf_attribute_type_normal)
                    {
                        nrmAcc = prim.attributes[a].data;
                    }
                    else if (prim.attributes[a].type == cgltf_attribute_type_color)
                    {
                        colAcc = prim.attributes[a].data;
                    }
                }
                if (posAcc == nullptr)
                {
                    continue;
                }
                const uint32_t base = static_cast<uint32_t>(out.vertices.size());
                const cgltf_size vCount = posAcc->count;
                for (cgltf_size vi = 0; vi < vCount; ++vi)
                {
                    float pos[3];
                    cgltf_accessor_read_float(posAcc, vi, pos, 3);
                    if (transform)
                    {
                        TransformPoint(transform, pos[0], pos[1], pos[2], pos);
                    }
                    ModelVertex v{};
                    v.position[0] = pos[0];
                    v.position[1] = pos[1];
                    v.position[2] = pos[2];
                    if (nrmAcc)
                    {
                        float n[3];
                        cgltf_accessor_read_float(nrmAcc, vi, n, 3);
                        v.normal[0] = n[0];
                        v.normal[1] = n[1];
                        v.normal[2] = n[2];
                    }
                    if (colAcc)
                    {
                        float c[4];
                        cgltf_accessor_read_float(colAcc, vi, c, 4);
                        v.color[0] = c[0];
                        v.color[1] = c[1];
                        v.color[2] = c[2];
                        out.colored = true;
                    }
                    else
                    {
                        v.color[0] = baseColor[0];
                        v.color[1] = baseColor[1];
                        v.color[2] = baseColor[2];
                        out.colored = true;
                    }
                    out.vertices.push_back(v);
                }
                if (idxAcc)
                {
                    for (cgltf_size ii = 0; ii < idxAcc->count; ++ii)
                    {
                        out.indices.push_back(base + static_cast<uint32_t>(cgltf_accessor_read_index(idxAcc, ii)));
                    }
                }
                else
                {
                    for (cgltf_size ii = 0; ii < vCount; ++ii)
                    {
                        out.indices.push_back(base + static_cast<uint32_t>(ii));
                    }
                }
            }
        }

        void WalkNode(cgltf_node* node, ModelMesh& out)
        {
            float transform[16];
            cgltf_node_transform_world(node, transform);
            if (node->mesh)
            {
                AppendMesh(node->mesh, transform, out);
            }
            for (cgltf_size i = 0; i < node->children_count; ++i)
            {
                WalkNode(node->children[i], out);
            }
        }
    }

    std::optional<ModelMesh> ParseGltf(std::span<const uint8_t> data, std::string_view pathHint, ReadSiblingFn readSibling)
    {
        (void)readSibling;
        cgltf_options options{};
        cgltf_data* gltf = nullptr;
        if (cgltf_parse(&options, data.data(), data.size(), &gltf) != cgltf_result_success || gltf == nullptr)
        {
            return std::nullopt;
        }
        const std::string path(pathHint);
        if (cgltf_load_buffers(&options, gltf, path.c_str()) != cgltf_result_success)
        {
            cgltf_free(gltf);
            return std::nullopt;
        }

        ModelMesh mesh;
        mesh.colored = true;
        cgltf_scene* scene = gltf->scene ? gltf->scene : (gltf->scenes_count > 0 ? &gltf->scenes[0] : nullptr);
        if (scene)
        {
            for (cgltf_size n = 0; n < scene->nodes_count; ++n)
            {
                WalkNode(scene->nodes[n], mesh);
            }
        }
        if (mesh.vertices.empty())
        {
            for (cgltf_size m = 0; m < gltf->meshes_count; ++m)
            {
                AppendMesh(&gltf->meshes[m], nullptr, mesh);
            }
        }
        cgltf_free(gltf);
        if (mesh.vertices.empty())
        {
            return std::nullopt;
        }
        return mesh;
    }
}
