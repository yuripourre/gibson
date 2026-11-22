#include "ModelStore.h"

#include "IsModelFile.h"
#include "MeshCache.h"
#include "ParseModel.h"

#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>

#include <fstream>
#include <vector>

namespace Gibson
{
    namespace
    {
        std::vector<uint8_t> ReadBytes(const char* path)
        {
            g_autofree char* data = nullptr;
            gsize length = 0;
            if (!g_file_get_contents(path, &data, &length, nullptr))
            {
                return {};
            }
            return {reinterpret_cast<uint8_t*>(data), reinterpret_cast<uint8_t*>(data) + length};
        }

        std::string Sha256Hex(const std::vector<uint8_t>& bytes)
        {
            GChecksum* sum = g_checksum_new(G_CHECKSUM_SHA256);
            g_checksum_update(sum, bytes.data(), bytes.size());
            g_autofree char* hex = g_strdup(g_checksum_get_string(sum));
            g_checksum_free(sum);
            return hex ? hex : std::string{};
        }

        // The biggest file beside a model read with it (a .mtl, a texture).
        constexpr goffset MaxSiblingBytes = 256 * 1024 * 1024;

        // Files beside the model, by a plain name: nothing above it or elsewhere (a
        // model may name any path, /dev/zero or ~/.ssh/id_ed25519 too), and only a
        // regular file of a sane size.
        ReadSiblingFn SiblingReader(const std::string& directory)
        {
            return [directory](std::string_view relative) -> std::optional<std::vector<uint8_t>> {
                std::string name(relative);
                while (!name.empty() && (name.back() == '\r' || name.back() == ' '))
                {
                    name.pop_back();
                }
                if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos ||
                    name.find('\0') != std::string::npos)
                {
                    return std::nullopt;
                }
                g_autofree char* path = g_build_filename(directory.c_str(), name.c_str(), nullptr);
                GStatBuf info{};
                if (g_lstat(path, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size > MaxSiblingBytes)
                {
                    return std::nullopt;
                }
                const auto bytes = ReadBytes(path);
                if (bytes.empty())
                {
                    return std::nullopt;
                }
                return bytes;
            };
        }

        ImportResult ImportFile(const std::string& modelsDir, const std::string& uri)
        {
            g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
            g_autofree char* path = g_file_get_path(file);
            if (path == nullptr)
            {
                return {{}, "not a local file"};
            }
            g_autofree char* baseName = g_path_get_basename(path);
            if (!IsModelFile(baseName))
            {
                return {{}, "not a supported model"};
            }
            const auto bytes = ReadBytes(path);
            if (bytes.empty())
            {
                return {{}, "cannot read file"};
            }
            g_autofree char* dir = g_path_get_dirname(path);
            auto parsed = ParseModelBytes(bytes, baseName, SiblingReader(dir));
            if (!parsed)
            {
                return {{}, "could not parse model"};
            }
            auto prepared = PrepareModel(std::move(*parsed));
            if (!prepared)
            {
                return {{}, "empty model"};
            }
            const std::vector<uint8_t> encoded = EncodeMesh(*prepared);
            const std::string key = Sha256Hex(encoded);
            g_mkdir_with_parents(modelsDir.c_str(), 0700);
            g_autofree char* outPath = g_build_filename(modelsDir.c_str(), (key + ".mesh").c_str(), nullptr);
            if (!g_file_test(outPath, G_FILE_TEST_EXISTS))
            {
                g_autoptr(GError) error = nullptr;
                if (!g_file_set_contents(outPath, reinterpret_cast<const char*>(encoded.data()), static_cast<gssize>(encoded.size()), &error))
                {
                    return {{}, error ? error->message : "cannot write cache"};
                }
            }
            return {key, {}};
        }

        struct ImportJob
        {
            std::string modelsDir;
            std::string uri;
            std::function<void(ImportResult)> done;
        };

        std::shared_ptr<const ModelMesh> DecodeFromDir(const std::string& modelsDir, const std::string& key)
        {
            g_autofree char* path = g_build_filename(modelsDir.c_str(), (key + ".mesh").c_str(), nullptr);
            const auto bytes = ReadBytes(path);
            if (bytes.empty())
            {
                return {};
            }
            const auto decoded = DecodeMesh(bytes);
            if (!decoded)
            {
                return {};
            }
            return std::make_shared<ModelMesh>(std::move(*decoded));
        }

        struct LoadJob
        {
            std::string modelsDir;
            std::vector<std::string> keys;
            std::function<void(std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>)> done;
            ModelStore* store;
        };
    }

    ModelStore::ModelStore(std::string modelsDir)
        : m_modelsDir{std::move(modelsDir)}
    {
    }

    void ModelStore::Import(const std::string& uri, std::function<void(ImportResult)> done)
    {
        auto* job = new ImportJob{m_modelsDir, uri, std::move(done)};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* job = static_cast<ImportJob*>(data);
                auto* imported = static_cast<ImportResult*>(g_task_propagate_pointer(G_TASK(result), nullptr));
                job->done(imported ? *imported : ImportResult{{}, "import failed"});
                delete imported;
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, [](GTask* task, gpointer, gpointer data, GCancellable*) {
            auto* job = static_cast<ImportJob*>(data);
            auto* result = new ImportResult(ImportFile(job->modelsDir, job->uri));
            g_task_return_pointer(task, result, [](gpointer p) { delete static_cast<ImportResult*>(p); });
        });
        g_object_unref(task);
    }

    std::shared_ptr<const ModelMesh> ModelStore::LoadOne(const std::string& key)
    {
        if (key.empty())
        {
            return {};
        }
        const auto cached = m_cache.find(key);
        if (cached != m_cache.end())
        {
            return cached->second;
        }
        g_autofree char* path = g_build_filename(m_modelsDir.c_str(), (key + ".mesh").c_str(), nullptr);
        const auto bytes = ReadBytes(path);
        if (bytes.empty())
        {
            return {};
        }
        const auto decoded = DecodeMesh(bytes);
        if (!decoded)
        {
            return {};
        }
        auto mesh = std::make_shared<ModelMesh>(std::move(*decoded));
        m_cache.emplace(key, mesh);
        return mesh;
    }

    void ModelStore::Load(const std::vector<std::string>& keys, std::function<void(std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>)> done)
    {
        auto* job = new LoadJob{m_modelsDir, std::move(keys), std::move(done), this};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* job = static_cast<LoadJob*>(data);
                auto* map = static_cast<std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>*>(g_task_propagate_pointer(G_TASK(result), nullptr));
                if (map)
                {
                    job->store->Remember(*map);
                    job->done(std::move(*map));
                    delete map;
                }
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, [](GTask* task, gpointer, gpointer data, GCancellable*) {
            auto* job = static_cast<LoadJob*>(data);
            auto* map = new std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>;
            for (const std::string& key : job->keys)
            {
                if (auto mesh = DecodeFromDir(job->modelsDir, key))
                {
                    map->emplace(key, mesh);
                }
            }
            g_task_return_pointer(task, map, [](gpointer p) { delete static_cast<decltype(map)>(p); });
        });
        g_object_unref(task);
    }

    std::shared_ptr<const ModelMesh> ModelStore::Get(const std::string& key) const
    {
        return const_cast<ModelStore*>(this)->LoadOne(key);
    }

    bool ModelStore::IsKey(const std::string& text)
    {
        return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
    }

    bool ModelStore::Has(const std::string& key) const
    {
        if (!IsKey(key))
        {
            return false;
        }
        g_autofree char* path = g_build_filename(m_modelsDir.c_str(), (key + ".mesh").c_str(), nullptr);
        return g_file_test(path, G_FILE_TEST_IS_REGULAR);
    }

    std::vector<uint8_t> ModelStore::Bytes(const std::string& key) const
    {
        if (!IsKey(key))
        {
            return {};
        }
        g_autofree char* path = g_build_filename(m_modelsDir.c_str(), (key + ".mesh").c_str(), nullptr);
        std::vector<uint8_t> bytes = ReadBytes(path);
        return bytes.size() <= MaxMeshBytes ? bytes : std::vector<uint8_t>{};
    }

    bool ModelStore::Adopt(const std::string& key, const std::vector<uint8_t>& bytes)
    {
        if (!IsKey(key) || bytes.empty() || bytes.size() > MaxMeshBytes || Sha256Hex(bytes) != key || !DecodeMesh(bytes))
        {
            return false;
        }
        if (Has(key))
        {
            return true;
        }
        g_mkdir_with_parents(m_modelsDir.c_str(), 0700);
        g_autofree char* path = g_build_filename(m_modelsDir.c_str(), (key + ".mesh").c_str(), nullptr);
        return g_file_set_contents(path, reinterpret_cast<const char*>(bytes.data()), static_cast<gssize>(bytes.size()), nullptr);
    }

    void ModelStore::Remember(const std::unordered_map<std::string, std::shared_ptr<const ModelMesh>>& loaded)
    {
        for (const auto& [key, mesh] : loaded)
        {
            m_cache[key] = mesh;
        }
    }
}
