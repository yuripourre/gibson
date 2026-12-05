#include "GltfParser.h"

#include <gdk-pixbuf/gdk-pixbuf.h>

#include "MeshLimits.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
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

        // A normal carried through `m` (column-major): by its cofactor matrix,
        // the inverse transpose up to scale, so a stretched node keeps its
        // normals square to the surface; flipped back when `m` mirrors.
        void TransformNormal(const float m[16], const float n[3], float out[3])
        {
            const float a0[3] = {m[0], m[1], m[2]};
            const float a1[3] = {m[4], m[5], m[6]};
            const float a2[3] = {m[8], m[9], m[10]};
            auto cross = [](const float u[3], const float v[3], float w[3]) {
                w[0] = u[1] * v[2] - u[2] * v[1];
                w[1] = u[2] * v[0] - u[0] * v[2];
                w[2] = u[0] * v[1] - u[1] * v[0];
            };
            float c0[3];
            float c1[3];
            float c2[3];
            cross(a1, a2, c0);
            cross(a2, a0, c1);
            cross(a0, a1, c2);
            const float det = a0[0] * c0[0] + a0[1] * c0[1] + a0[2] * c0[2];
            const float sign = det < 0 ? -1.0f : 1.0f;
            float length = 0;
            for (int i = 0; i < 3; ++i)
            {
                out[i] = sign * (n[0] * c0[i] + n[1] * c1[i] + n[2] * c2[i]);
                length += out[i] * out[i];
            }
            length = std::sqrt(length);
            if (length > 1e-12f)
            {
                for (int i = 0; i < 3; ++i)
                {
                    out[i] /= length;
                }
            }
        }

        // glTF's sampler wrap modes (the GL enums).
        constexpr int Repeat = 10497;
        constexpr int ClampToEdge = 33071;
        constexpr int MirroredRepeat = 33648;

        // A decoded picture, RGB in 0..1.
        struct Picture
        {
            int width{};
            int height{};
            std::vector<float> rgb;
        };

        // A picture and how its texture wraps.
        struct Texture
        {
            const Picture* picture{};
            int wrapS{Repeat};
            int wrapT{Repeat};
        };

        std::optional<Picture> DecodePicture(const uint8_t* bytes, size_t size)
        {
            g_autoptr(GdkPixbufLoader) loader = gdk_pixbuf_loader_new();
            const bool written = gdk_pixbuf_loader_write(loader, bytes, size, nullptr);
            // Closed either way, as the loader wants.
            const bool closed = gdk_pixbuf_loader_close(loader, nullptr);
            GdkPixbuf* pixbuf = written && closed ? gdk_pixbuf_loader_get_pixbuf(loader) : nullptr;
            if (pixbuf == nullptr || gdk_pixbuf_get_bits_per_sample(pixbuf) != 8)
            {
                return std::nullopt;
            }
            Picture picture;
            picture.width = gdk_pixbuf_get_width(pixbuf);
            picture.height = gdk_pixbuf_get_height(pixbuf);
            const int channels = gdk_pixbuf_get_n_channels(pixbuf);
            const int stride = gdk_pixbuf_get_rowstride(pixbuf);
            const guchar* pixels = gdk_pixbuf_read_pixels(pixbuf);
            if (picture.width <= 0 || picture.height <= 0 || channels < 3)
            {
                return std::nullopt;
            }
            picture.rgb.resize(static_cast<size_t>(picture.width) * picture.height * 3);
            for (int y = 0; y < picture.height; ++y)
            {
                for (int x = 0; x < picture.width; ++x)
                {
                    const guchar* px = pixels + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * channels;
                    float* to = &picture.rgb[(static_cast<size_t>(y) * picture.width + x) * 3];
                    to[0] = px[0] / 255.0f;
                    to[1] = px[1] / 255.0f;
                    to[2] = px[2] / 255.0f;
                }
            }
            return picture;
        }

        // The bytes of an image: in the .glb's buffer, a data: URI, or a file beside the .gltf.
        std::optional<Picture> LoadPicture(const cgltf_image* image, const ReadSiblingFn& readSibling)
        {
            if (image->buffer_view != nullptr)
            {
                const cgltf_buffer_view* view = image->buffer_view;
                if (view->buffer == nullptr || view->buffer->data == nullptr || view->offset + view->size > view->buffer->size)
                {
                    return std::nullopt;
                }
                return DecodePicture(static_cast<const uint8_t*>(view->buffer->data) + view->offset, view->size);
            }
            if (image->uri == nullptr)
            {
                return std::nullopt;
            }
            const std::string uri = image->uri;
            if (uri.rfind("data:", 0) == 0)
            {
                const size_t comma = uri.find(";base64,");
                if (comma == std::string::npos)
                {
                    return std::nullopt;
                }
                const std::string encoded = uri.substr(comma + 8);
                gsize length = 0;
                g_autofree guchar* decoded = g_base64_decode(encoded.c_str(), &length);
                return decoded != nullptr ? DecodePicture(decoded, length) : std::nullopt;
            }
            if (!readSibling)
            {
                return std::nullopt;
            }
            std::string relative = uri;
            cgltf_decode_uri(relative.data());
            relative.resize(std::strlen(relative.c_str()));
            const auto bytes = readSibling(relative);
            return bytes ? DecodePicture(bytes->data(), bytes->size()) : std::nullopt;
        }

        float Wrap(float t, int mode)
        {
            // Anything else repeats.
            if (mode == ClampToEdge)
            {
                return std::clamp(t, 0.0f, 1.0f);
            }
            if (mode == MirroredRepeat)
            {
                const float period = t - 2 * std::floor(t / 2);
                return period > 1 ? 2 - period : period;
            }
            return t - std::floor(t);
        }

        void Sample(const Texture& texture, float u, float v, float out[3])
        {
            const Picture& picture = *texture.picture;
            if (!std::isfinite(u) || !std::isfinite(v))
            {
                u = 0;
                v = 0;
            }
            // Texel centres sit at half steps; v runs down the image, as glTF's does.
            const float x = Wrap(u, texture.wrapS) * picture.width - 0.5f;
            const float y = Wrap(v, texture.wrapT) * picture.height - 0.5f;
            const float fx = std::floor(x);
            const float fy = std::floor(y);
            const float ax = x - fx;
            const float ay = y - fy;
            auto at = [&](int px, int py) {
                const bool repeatX = texture.wrapS == Repeat;
                const bool repeatY = texture.wrapT == Repeat;
                px = repeatX ? ((px % picture.width) + picture.width) % picture.width : std::clamp(px, 0, picture.width - 1);
                py = repeatY ? ((py % picture.height) + picture.height) % picture.height : std::clamp(py, 0, picture.height - 1);
                return &picture.rgb[(static_cast<size_t>(py) * picture.width + px) * 3];
            };
            const int x0 = static_cast<int>(fx);
            const int y0 = static_cast<int>(fy);
            const float* c00 = at(x0, y0);
            const float* c10 = at(x0 + 1, y0);
            const float* c01 = at(x0, y0 + 1);
            const float* c11 = at(x0 + 1, y0 + 1);
            for (int i = 0; i < 3; ++i)
            {
                out[i] = (c00[i] * (1 - ax) + c10[i] * ax) * (1 - ay) + (c01[i] * (1 - ax) + c11[i] * ax) * ay;
            }
        }

        // Decoded once per image: the primitives of one model mostly share theirs.
        struct Pictures
        {
            const ReadSiblingFn& readSibling;
            std::map<const cgltf_image*, std::optional<Picture>> decoded;

            std::optional<Texture> Of(const cgltf_texture* texture)
            {
                if (texture == nullptr || texture->image == nullptr)
                {
                    return std::nullopt;
                }
                auto found = decoded.find(texture->image);
                if (found == decoded.end())
                {
                    found = decoded.emplace(texture->image, LoadPicture(texture->image, readSibling)).first;
                }
                if (!found->second)
                {
                    return std::nullopt;
                }
                const cgltf_sampler* sampler = texture->sampler;
                return Texture{&*found->second, sampler ? sampler->wrap_s : Repeat, sampler ? sampler->wrap_t : Repeat};
            }
        };

        // A textured face is split until its edges cover no more of the picture
        // than this, so a keypad or a screen survives being baked into vertices.
        constexpr float TextureUvEdge = 0.04f;
        // Longer than a picture is wide: a seam that jumps across it, not a face.
        // A midpoint there would sample the middle of the picture.
        constexpr float LongestTextureEdge = 1.2f;
        constexpr int TextureRefinePasses = 16;
        // Tangent-space light for a normal map. A flat texel, straight out of the
        // surface, is (0, 0, 1) and keeps the albedo; the weave of a cloth darkens.
        constexpr float NormalLightX = -0.45f;
        constexpr float NormalLightY = 0.35f;
        constexpr float NormalLightZ = 1.0f;
        constexpr float NormalShadeFloor = 0.45f;

        std::vector<float> TextureUv(const cgltf_texture_view& view, cgltf_accessor* uvAcc, size_t count)
        {
            std::vector<float> uv(count * 2);
            for (size_t i = 0; i < count; ++i)
            {
                float t[2] = {0, 0};
                cgltf_accessor_read_float(uvAcc, i, t, 2);
                if (view.has_transform)
                {
                    // KHR_texture_transform: scale, then rotate, then offset.
                    const cgltf_texture_transform& tr = view.transform;
                    const float sx = t[0] * tr.scale[0];
                    const float sy = t[1] * tr.scale[1];
                    const float c = std::cos(tr.rotation);
                    const float s = std::sin(tr.rotation);
                    t[0] = c * sx + s * sy + tr.offset[0];
                    t[1] = -s * sx + c * sy + tr.offset[1];
                }
                uv[i * 2] = t[0];
                uv[i * 2 + 1] = t[1];
            }
            return uv;
        }

        float UvEdge(const std::vector<float>& uv, uint32_t base, uint32_t a, uint32_t b)
        {
            if (a < base || b < base)
            {
                return 0;
            }
            const size_t ia = static_cast<size_t>(a - base) * 2;
            const size_t ib = static_cast<size_t>(b - base) * 2;
            if (ia + 1 >= uv.size() || ib + 1 >= uv.size())
            {
                return 0;
            }
            return std::hypot(uv[ia] - uv[ib], uv[ia + 1] - uv[ib + 1]);
        }

        // The picture only exists at the vertices, so a triangle that covers a
        // keypad in one face comes out one flat colour. Halve any edge that
        // spans more of the picture than TextureUvEdge, until the mesh is at
        // MaxModelTriangles: past that, simplification would collapse the new
        // vertices and throw the colour away.
        void RefineTexture(std::vector<ModelVertex>& vertices, std::vector<uint32_t>& indices, std::vector<float>& uv, size_t firstIndex, uint32_t base)
        {
            // This primitive was appended whole, so a mesh already at the cap can
            // sit a few triangles over. Drop those rather than let simplification
            // merge the new vertices and throw their colours away.
            if (indices.size() / 3 > MaxModelTriangles)
            {
                indices.resize(static_cast<size_t>(MaxModelTriangles) * 3);
                return;
            }
            for (int pass = 0; pass < TextureRefinePasses; ++pass)
            {
                const uint32_t before = static_cast<uint32_t>(indices.size() / 3);
                if (before >= MaxModelTriangles || firstIndex > indices.size())
                {
                    return;
                }
                std::unordered_map<uint64_t, uint32_t> midpoints;
                std::vector<uint32_t> next;
                next.reserve(indices.size() - firstIndex);
                uint32_t added = 0;
                bool split = false;
                auto midpoint = [&](uint32_t a, uint32_t b) {
                    const uint32_t lo = std::min(a, b);
                    const uint32_t hi = std::max(a, b);
                    const uint64_t key = (static_cast<uint64_t>(lo) << 32) | hi;
                    const auto found = midpoints.find(key);
                    if (found != midpoints.end())
                    {
                        return found->second;
                    }
                    const ModelVertex& va = vertices[a];
                    const ModelVertex& vb = vertices[b];
                    ModelVertex v{};
                    for (int i = 0; i < 3; ++i)
                    {
                        v.position[i] = (va.position[i] + vb.position[i]) * 0.5f;
                        v.normal[i] = va.normal[i] + vb.normal[i];
                        v.color[i] = (va.color[i] + vb.color[i]) * 0.5f;
                    }
                    const float length = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
                    if (length > 1e-8f)
                    {
                        v.normal[0] /= length;
                        v.normal[1] /= length;
                        v.normal[2] /= length;
                    }
                    else
                    {
                        std::copy(va.normal, va.normal + 3, v.normal);
                    }
                    const uint32_t index = static_cast<uint32_t>(vertices.size());
                    vertices.push_back(v);
                    const size_t ia = static_cast<size_t>(a - base) * 2;
                    const size_t ib = static_cast<size_t>(b - base) * 2;
                    uv.push_back((uv[ia] + uv[ib]) * 0.5f);
                    uv.push_back((uv[ia + 1] + uv[ib + 1]) * 0.5f);
                    midpoints.emplace(key, index);
                    return index;
                };
                for (size_t t = firstIndex; t + 2 < indices.size(); t += 3)
                {
                    const uint32_t corner[3] = {indices[t], indices[t + 1], indices[t + 2]};
                    int which = -1;
                    float longest = TextureUvEdge;
                    for (int edge = 0; edge < 3; ++edge)
                    {
                        const float len = UvEdge(uv, base, corner[edge], corner[(edge + 1) % 3]);
                        if (len > longest && len <= LongestTextureEdge)
                        {
                            which = edge;
                            longest = len;
                        }
                    }
                    if (which >= 0 && before + added + 1 <= MaxModelTriangles)
                    {
                        const uint32_t a = corner[which];
                        const uint32_t b = corner[(which + 1) % 3];
                        const uint32_t c = corner[(which + 2) % 3];
                        const uint32_t mid = midpoint(a, b);
                        next.insert(next.end(), {a, mid, c, mid, b, c});
                        ++added;
                        split = true;
                    }
                    else
                    {
                        next.insert(next.end(), corner, corner + 3);
                    }
                }
                if (!split)
                {
                    return;
                }
                indices.erase(indices.begin() + static_cast<std::ptrdiff_t>(firstIndex), indices.end());
                indices.insert(indices.end(), next.begin(), next.end());
            }
        }

        // A flat normal keeps the albedo. Tilt, as a cloth's weave, only darkens.
        float NormalShade(const float rgb[3])
        {
            float n[3] = {rgb[0] * 2.0f - 1.0f, rgb[1] * 2.0f - 1.0f, rgb[2] * 2.0f - 1.0f};
            const float nLength = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (nLength < 1e-3f)
            {
                return 1.0f;
            }
            n[0] /= nLength;
            n[1] /= nLength;
            n[2] /= nLength;
            const float lightLength = std::sqrt(NormalLightX * NormalLightX + NormalLightY * NormalLightY + NormalLightZ * NormalLightZ);
            const float ndotl = (n[0] * NormalLightX + n[1] * NormalLightY + n[2] * NormalLightZ) / lightLength;
            const float flat = NormalLightZ / lightLength;
            return std::clamp(ndotl / flat, NormalShadeFloor, 1.0f);
        }

        // The base colour texture, baked into the vertices: each vertex takes the
        // average of the texture over the corners of its triangles, sampled a
        // little inside each triangle so that an island's padding past its edge
        // does not bleed in. `normal`, when the material has one, darkens by its
        // tilt so a weave reads as cloth. Multiplies the vertex colour from `first`.
        void BakeTexture(const Texture& texture, const Texture* normal, const std::vector<float>& uv, const std::vector<uint32_t>& indices, size_t firstIndex,
            uint32_t first, std::vector<ModelVertex>& vertices)
        {
            const size_t count = uv.size() / 2;
            std::vector<float> sum(count * 3, 0.0f);
            std::vector<uint32_t> samples(count, 0);
            // Toward the corner, but inside the triangle.
            constexpr float Near = 0.6f;
            constexpr float Far = (1 - Near) / 2;
            for (size_t t = firstIndex; t + 2 < indices.size(); t += 3)
            {
                const uint32_t corner[3] = {indices[t] - first, indices[t + 1] - first, indices[t + 2] - first};
                if (corner[0] >= count || corner[1] >= count || corner[2] >= count)
                {
                    continue;
                }
                for (int k = 0; k < 3; ++k)
                {
                    const uint32_t a = corner[k];
                    const uint32_t b = corner[(k + 1) % 3];
                    const uint32_t c = corner[(k + 2) % 3];
                    const float u = Near * uv[a * 2] + Far * (uv[b * 2] + uv[c * 2]);
                    const float v = Near * uv[a * 2 + 1] + Far * (uv[b * 2 + 1] + uv[c * 2 + 1]);
                    float rgb[3];
                    Sample(texture, u, v, rgb);
                    if (normal != nullptr)
                    {
                        float tilt[3];
                        Sample(*normal, u, v, tilt);
                        const float shade = NormalShade(tilt);
                        rgb[0] *= shade;
                        rgb[1] *= shade;
                        rgb[2] *= shade;
                    }
                    sum[a * 3] += rgb[0];
                    sum[a * 3 + 1] += rgb[1];
                    sum[a * 3 + 2] += rgb[2];
                    ++samples[a];
                }
            }
            for (size_t i = 0; i < count; ++i)
            {
                float rgb[3];
                if (samples[i] > 0)
                {
                    rgb[0] = sum[i * 3] / samples[i];
                    rgb[1] = sum[i * 3 + 1] / samples[i];
                    rgb[2] = sum[i * 3 + 2] / samples[i];
                }
                else
                {
                    Sample(texture, uv[i * 2], uv[i * 2 + 1], rgb);
                }
                float* color = vertices[first + i].color;
                color[0] *= rgb[0];
                color[1] *= rgb[1];
                color[2] *= rgb[2];
            }
        }

        cgltf_accessor* TexCoords(const cgltf_primitive& prim, int set)
        {
            for (cgltf_size a = 0; a < prim.attributes_count; ++a)
            {
                if (prim.attributes[a].type == cgltf_attribute_type_texcoord && prim.attributes[a].index == set)
                {
                    return prim.attributes[a].data;
                }
            }
            return nullptr;
        }

        // glTF keeps baseColorFactor and COLOR_0 in linear light; the
        // renderer, like the textures, works in sRGB as the screen shows it.
        float LinearToSrgb(float linear)
        {
            const float c = std::clamp(linear, 0.0f, 1.0f);
            return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
        }

        void AppendMesh(cgltf_mesh* mesh, const float* transform, ModelMesh& out, Pictures& pictures)
        {
            for (cgltf_size p = 0; p < mesh->primitives_count; ++p)
            {
                const cgltf_primitive& prim = mesh->primitives[p];
                float baseColor[3] = {1, 1, 1};
                if (prim.material && prim.material->has_pbr_metallic_roughness)
                {
                    const float* c = prim.material->pbr_metallic_roughness.base_color_factor;
                    baseColor[0] = LinearToSrgb(c[0]);
                    baseColor[1] = LinearToSrgb(c[1]);
                    baseColor[2] = LinearToSrgb(c[2]);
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
                const size_t firstIndex = out.indices.size();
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
                        if (transform)
                        {
                            float turned[3];
                            TransformNormal(transform, n, turned);
                            std::copy(turned, turned + 3, n);
                        }
                        v.normal[0] = n[0];
                        v.normal[1] = n[1];
                        v.normal[2] = n[2];
                    }
                    if (colAcc)
                    {
                        float c[4];
                        cgltf_accessor_read_float(colAcc, vi, c, 4);
                        v.color[0] = baseColor[0] * LinearToSrgb(c[0]);
                        v.color[1] = baseColor[1] * LinearToSrgb(c[1]);
                        v.color[2] = baseColor[2] * LinearToSrgb(c[2]);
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
                    // An index past this primitive's vertices would reach into other
                    // memory (texture baking writes through them): the file is lying,
                    // so the primitive is left out.
                    bool inRange = true;
                    for (cgltf_size ii = 0; ii < idxAcc->count && inRange; ++ii)
                    {
                        const cgltf_size index = cgltf_accessor_read_index(idxAcc, ii);
                        inRange = index < vCount;
                        out.indices.push_back(base + static_cast<uint32_t>(index));
                    }
                    if (!inRange)
                    {
                        out.vertices.resize(base);
                        out.indices.resize(firstIndex);
                        continue;
                    }
                }
                else
                {
                    for (cgltf_size ii = 0; ii < vCount; ++ii)
                    {
                        out.indices.push_back(base + static_cast<uint32_t>(ii));
                    }
                }
                // Only triangles carry a texture onto their corners.
                if (prim.type == cgltf_primitive_type_triangles && prim.material && prim.material->has_pbr_metallic_roughness)
                {
                    const cgltf_texture_view& view = prim.material->pbr_metallic_roughness.base_color_texture;
                    const int set = view.has_transform && view.transform.has_texcoord ? view.transform.texcoord : view.texcoord;
                    cgltf_accessor* uvAcc = TexCoords(prim, set);
                    const std::optional<Texture> texture = pictures.Of(view.texture);
                    if (texture && uvAcc != nullptr && uvAcc->count >= vCount)
                    {
                        std::vector<float> uv = TextureUv(view, uvAcc, static_cast<size_t>(vCount));
                        RefineTexture(out.vertices, out.indices, uv, firstIndex, base);
                        const cgltf_texture_view& normalView = prim.material->normal_texture;
                        std::optional<Texture> normal;
                        const Texture* normalTex = nullptr;
                        // Same coordinates as the colour, or the tilt would land on the wrong part.
                        if (normalView.texture != nullptr && normalView.texcoord == set && !normalView.has_transform)
                        {
                            normal = pictures.Of(normalView.texture);
                            if (normal)
                            {
                                normalTex = &*normal;
                            }
                        }
                        BakeTexture(*texture, normalTex, uv, out.indices, firstIndex, base, out.vertices);
                    }
                }
            }
        }

        void WalkNode(cgltf_node* node, ModelMesh& out, Pictures& pictures)
        {
            float transform[16];
            cgltf_node_transform_world(node, transform);
            if (node->mesh)
            {
                AppendMesh(node->mesh, transform, out, pictures);
            }
            for (cgltf_size i = 0; i < node->children_count; ++i)
            {
                WalkNode(node->children[i], out, pictures);
            }
        }
    }

    std::optional<ModelMesh> ParseGltf(std::span<const uint8_t> data, std::string_view /*pathHint*/, ReadSiblingFn readSibling)
    {
        cgltf_options options{};
        cgltf_data* gltf = nullptr;
        if (cgltf_parse(&options, data.data(), data.size(), &gltf) != cgltf_result_success || gltf == nullptr)
        {
            return std::nullopt;
        }
        // Buffers in files are read through readSibling, which takes only a plain
        // name beside the model (never /dev/zero or ~/.ssh/id_ed25519); with no
        // path, cgltf itself reads no file, only the .glb's own chunk and data: URIs.
        for (cgltf_size i = 0; i < gltf->buffers_count; ++i)
        {
            cgltf_buffer& buffer = gltf->buffers[i];
            if (buffer.data != nullptr || buffer.uri == nullptr || std::string_view(buffer.uri).starts_with("data:"))
            {
                continue;
            }
            std::string uri(buffer.uri);
            uri.resize(cgltf_decode_uri(uri.data()));
            const std::optional<std::vector<uint8_t>> bytes = readSibling ? readSibling(uri) : std::nullopt;
            void* copy = bytes && bytes->size() >= buffer.size && buffer.size > 0 ? std::malloc(buffer.size) : nullptr;
            if (copy == nullptr)
            {
                cgltf_free(gltf);
                return std::nullopt;
            }
            std::memcpy(copy, bytes->data(), buffer.size);
            buffer.data = copy;
            buffer.data_free_method = cgltf_data_free_method_memory_free;
        }
        // cgltf_validate checks every accessor and view against its buffer, so the
        // reads below stay inside what was loaded.
        if (cgltf_load_buffers(&options, gltf, nullptr) != cgltf_result_success || cgltf_validate(gltf) != cgltf_result_success)
        {
            cgltf_free(gltf);
            return std::nullopt;
        }

        ModelMesh mesh;
        mesh.colored = true;
        Pictures pictures{readSibling, {}};
        cgltf_scene* scene = gltf->scene ? gltf->scene : (gltf->scenes_count > 0 ? &gltf->scenes[0] : nullptr);
        if (scene)
        {
            for (cgltf_size n = 0; n < scene->nodes_count; ++n)
            {
                WalkNode(scene->nodes[n], mesh, pictures);
            }
        }
        if (mesh.vertices.empty())
        {
            for (cgltf_size m = 0; m < gltf->meshes_count; ++m)
            {
                AppendMesh(&gltf->meshes[m], nullptr, mesh, pictures);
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
