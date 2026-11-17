#include "ServiceModel.h"

#include "IsModelFile.h"
#include "ParseModel.h"

#include <glib.h>

#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace Gibson
{
    namespace
    {
        std::optional<std::vector<uint8_t>> ReadBytes(const std::string& path)
        {
            g_autofree char* data = nullptr;
            gsize length = 0;
            if (!g_file_get_contents(path.c_str(), &data, &length, nullptr) || length == 0)
            {
                return std::nullopt;
            }
            return std::vector<uint8_t>(reinterpret_cast<uint8_t*>(data), reinterpret_cast<uint8_t*>(data) + length);
        }

        std::shared_ptr<const ModelMesh> Load(const std::string& path)
        {
            g_autofree char* name = g_path_get_basename(path.c_str());
            if (!IsModelFile(name))
            {
                return {};
            }
            const auto bytes = ReadBytes(path);
            if (!bytes)
            {
                return {};
            }
            g_autofree char* folder = g_path_get_dirname(path.c_str());
            const std::string directory = folder;
            // An OBJ's materials, beside it.
            const ReadSiblingFn sibling = [directory](std::string_view relative) {
                g_autofree char* beside = g_build_filename(directory.c_str(), std::string(relative).c_str(), nullptr);
                return ReadBytes(beside);
            };
            auto parsed = ParseModelBytes(*bytes, path, sibling);
            if (!parsed)
            {
                return {};
            }
            auto prepared = PrepareModel(std::move(*parsed));
            if (!prepared || prepared->size.y <= 0)
            {
                return {};
            }
            return std::make_shared<const ModelMesh>(std::move(*prepared));
        }
    }

    std::shared_ptr<const ModelMesh> ServiceModel(const std::string& path)
    {
        static std::mutex lock;
        static std::map<std::string, std::shared_ptr<const ModelMesh>> loaded;
        if (path.empty())
        {
            return {};
        }
        const std::lock_guard<std::mutex> guard(lock);
        const auto found = loaded.find(path);
        if (found != loaded.end())
        {
            return found->second;
        }
        return loaded[path] = Load(path);
    }
}
