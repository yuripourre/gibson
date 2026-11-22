#pragma once

#include "ModelMesh.h"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Gibson
{
    struct ImportResult
    {
        std::string key;
        std::string error;
    };

    // Reads model files, writes the mesh cache under `modelsDir`, keeps loaded meshes in memory.
    class ModelStore
    {
    public:
        explicit ModelStore(std::string modelsDir);

        const std::string& Directory() const { return m_modelsDir; }

        // Parses `uri`, fits and simplifies, writes `<key>.mesh`. `done` runs on the main thread.
        void Import(const std::string& uri, std::function<void(ImportResult)> done);

        // Loads each key from cache (or memory). Missing keys are omitted from the map.
        void Load(const std::vector<std::string>& keys, std::function<void(std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>)> done);

        std::shared_ptr<const ModelMesh> Get(const std::string& key) const;

        // Whether `<key>.mesh` is here.
        bool Has(const std::string& key) const;
        // The stored mesh's bytes, as another computer is sent them; empty when not here.
        std::vector<uint8_t> Bytes(const std::string& key) const;
        // Keeps a mesh another computer sent: only when `bytes` are what `key`
        // names (their SHA-256), no bigger than MaxMeshBytes, and decode to a
        // sound mesh (DecodeMesh). Writes `<key>.mesh`; false otherwise.
        bool Adopt(const std::string& key, const std::vector<uint8_t>& bytes);

        // A stored mesh is at most this big; 8000 triangles take well under it.
        static constexpr size_t MaxMeshBytes = 2 * 1024 * 1024;
        // Whether `text` could be a key: 64 lowercase hex digits.
        static bool IsKey(const std::string& text);

    private:
        std::shared_ptr<const ModelMesh> LoadOne(const std::string& key);
        void Remember(const std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>& loaded);

        std::string m_modelsDir;
        mutable std::unordered_map<std::string, std::shared_ptr<const ModelMesh>> m_cache;
    };
}
