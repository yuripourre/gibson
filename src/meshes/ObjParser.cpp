#include "ObjParser.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace Gibson
{
    namespace
    {
        struct Material
        {
            float kd[3]{0.8f, 0.8f, 0.8f};
        };

        void ParseMtl(std::string_view text, std::unordered_map<std::string, Material>& materials)
        {
            Material current;
            std::string name = "default";
            std::istringstream in{std::string(text)};
            std::string word;
            while (in >> word)
            {
                if (word == "newmtl")
                {
                    materials[name] = current;
                    in >> name;
                    current = Material{};
                }
                else if (word == "Kd")
                {
                    in >> current.kd[0] >> current.kd[1] >> current.kd[2];
                }
            }
            materials[name] = current;
        }

        int ParseIndex(const std::string& token, int count)
        {
            char* end = nullptr;
            long v = std::strtol(token.c_str(), &end, 10);
            if (end == token.c_str())
            {
                return 0;
            }
            if (v < 0)
            {
                v = count + v + 1;
            }
            return static_cast<int>(v);
        }
    }

    std::optional<ModelMesh> ParseObj(std::span<const uint8_t> objData, ReadSiblingFn readSibling)
    {
        std::unordered_map<std::string, Material> materials;
        materials["default"] = Material{};

        const std::string objText(reinterpret_cast<const char*>(objData.data()), objData.size());
        std::istringstream scan{objText};
        std::string line;
        while (std::getline(scan, line))
        {
            if (line.starts_with("mtllib "))
            {
                const std::string mtlName = line.substr(7);
                if (readSibling)
                {
                    if (auto bytes = readSibling(mtlName))
                    {
                        ParseMtl(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()), materials);
                    }
                }
            }
        }

        std::vector<Vec3> positions;
        std::vector<Vec3> normals;
        ModelMesh mesh;
        mesh.colored = true;
        Material active = materials["default"];

        std::istringstream in{objText};
        while (std::getline(in, line))
        {
            if (line.empty() || line[0] == '#')
            {
                continue;
            }
            std::istringstream ls{line};
            std::string tag;
            ls >> tag;
            if (tag == "v")
            {
                Vec3 p{};
                ls >> p.x >> p.y >> p.z;
                positions.push_back(p);
            }
            else if (tag == "vn")
            {
                Vec3 n{};
                ls >> n.x >> n.y >> n.z;
                normals.push_back(n);
            }
            else if (tag == "usemtl")
            {
                std::string name;
                ls >> name;
                const auto it = materials.find(name);
                active = it != materials.end() ? it->second : materials["default"];
            }
            else if (tag == "f")
            {
                std::vector<std::string> tokens;
                std::string tok;
                while (ls >> tok)
                {
                    tokens.push_back(tok);
                }
                if (tokens.size() < 3)
                {
                    continue;
                }
                auto corner = [&](const std::string& face) {
                    std::string vPart = face;
                    std::string vtPart;
                    std::string vnPart;
                    const size_t s1 = face.find('/');
                    if (s1 != std::string::npos)
                    {
                        vPart = face.substr(0, s1);
                        const size_t s2 = face.find('/', s1 + 1);
                        if (s2 == std::string::npos)
                        {
                            vtPart = face.substr(s1 + 1);
                        }
                        else
                        {
                            vtPart = face.substr(s1 + 1, s2 - s1 - 1);
                            vnPart = face.substr(s2 + 1);
                        }
                    }
                    const int vi = ParseIndex(vPart, static_cast<int>(positions.size()));
                    const int ni = vnPart.empty() ? 0 : ParseIndex(vnPart, static_cast<int>(normals.size()));
                    ModelVertex vert{};
                    if (vi >= 1 && vi <= static_cast<int>(positions.size()))
                    {
                        const Vec3& p = positions[static_cast<size_t>(vi - 1)];
                        vert.position[0] = p.x;
                        vert.position[1] = p.y;
                        vert.position[2] = p.z;
                    }
                    if (ni >= 1 && ni <= static_cast<int>(normals.size()))
                    {
                        const Vec3& n = normals[static_cast<size_t>(ni - 1)];
                        vert.normal[0] = n.x;
                        vert.normal[1] = n.y;
                        vert.normal[2] = n.z;
                    }
                    vert.color[0] = active.kd[0];
                    vert.color[1] = active.kd[1];
                    vert.color[2] = active.kd[2];
                    return vert;
                };
                const uint32_t i0 = static_cast<uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back(corner(tokens[0]));
                for (size_t t = 2; t < tokens.size(); ++t)
                {
                    mesh.vertices.push_back(corner(tokens[t - 1]));
                    mesh.vertices.push_back(corner(tokens[t]));
                    mesh.indices.push_back(i0);
                    mesh.indices.push_back(static_cast<uint32_t>(mesh.vertices.size() - 2));
                    mesh.indices.push_back(static_cast<uint32_t>(mesh.vertices.size() - 1));
                }
            }
        }
        if (mesh.vertices.empty())
        {
            return std::nullopt;
        }
        return mesh;
    }
}
