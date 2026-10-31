#include "WorldFile.h"

#include <glib/gstdio.h>

#include <cmath>
#include <iostream>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr const char* GroupPrefix = "object ";
        constexpr int FolderMode = 0700;
        // The keys every kind has; the rest belong to the kind or to `properties`.
        constexpr const char* TypeKey = "type";
        constexpr const char* NameKey = "name";
        constexpr const char* TargetKey = "target";
        constexpr const char* ModelKey = "model";
        constexpr const char* XKey = "x";
        constexpr const char* ZKey = "z";

        std::string ReadString(GKeyFile* file, const char* group, const char* key)
        {
            g_autofree char* value = g_key_file_get_string(file, group, key, nullptr);
            return value ? value : "";
        }

        float ReadFloat(GKeyFile* file, const char* group, const char* key)
        {
            const double value = g_key_file_get_double(file, group, key, nullptr);
            return std::isfinite(value) ? static_cast<float>(value) : 0;
        }

        // The keys of a group that the common loader does not take.
        ObjectFields OtherFields(GKeyFile* file, const char* group)
        {
            static const std::set<std::string> common{TypeKey, NameKey, TargetKey, ModelKey, XKey, ZKey};
            ObjectFields fields;
            gsize count = 0;
            g_auto(GStrv) keys = g_key_file_get_keys(file, group, &count, nullptr);
            for (gsize i = 0; keys != nullptr && i < count; ++i)
            {
                if (common.count(keys[i]) == 0)
                {
                    fields[keys[i]] = ReadString(file, group, keys[i]);
                }
            }
            return fields;
        }

        void WriteOptional(GKeyFile* file, const char* group, const char* key, const std::string& value)
        {
            if (!value.empty())
            {
                g_key_file_set_string(file, group, key, value.c_str());
            }
        }
    }

    bool WorldFile::Read(std::string& data) const
    {
        g_autofree char* contents = nullptr;
        gsize length = 0;
        if (!g_file_get_contents(m_path.c_str(), &contents, &length, nullptr))
        {
            return false;
        }
        data.assign(contents, length);
        return true;
    }

    void WorldFile::Write(const std::string& data) const
    {
        g_autofree char* directory = g_path_get_dirname(m_path.c_str());
        g_mkdir_with_parents(directory, FolderMode);
        g_autoptr(GError) error = nullptr;
        if (!g_file_set_contents(m_path.c_str(), data.c_str(), static_cast<gssize>(data.size()), &error))
        {
            std::cerr << "cannot save " << m_path << ": " << error->message << std::endl;
        }
    }

    bool WorldFile::Parse(const std::string& data, std::vector<WorldObject>& objects) const
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        if (!g_key_file_load_from_data(file, data.c_str(), data.size(), G_KEY_FILE_NONE, nullptr))
        {
            return false;
        }
        objects.clear();
        gsize count = 0;
        g_auto(GStrv) groups = g_key_file_get_groups(file, &count);
        for (gsize i = 0; i < count; ++i)
        {
            const char* group = groups[i];
            if (!g_str_has_prefix(group, GroupPrefix))
            {
                continue;
            }
            WorldObject object;
            object.id = group + std::char_traits<char>::length(GroupPrefix);
            // A type nobody knows is a path, as before.
            object.kind = m_kinds.Resolve(ReadString(file, group, TypeKey));
            object.name = ReadString(file, group, NameKey);
            object.target = ReadString(file, group, TargetKey);
            object.model = ReadString(file, group, ModelKey);
            object.x = ReadFloat(file, group, XKey);
            object.z = ReadFloat(file, group, ZKey);
            ObjectFields fields = OtherFields(file, group);
            m_kinds.Of(object).Load(fields, object);
            object.properties = std::move(fields);
            objects.push_back(std::move(object));
        }
        return true;
    }

    std::string WorldFile::Serialize(const std::vector<WorldObject>& objects) const
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        for (const WorldObject& object : objects)
        {
            const std::string group = GroupPrefix + object.id;
            const char* g = group.c_str();
            g_key_file_set_string(file, g, TypeKey, object.kind.c_str());
            WriteOptional(file, g, NameKey, object.name);
            WriteOptional(file, g, TargetKey, object.target);
            ObjectFields fields = object.properties;
            m_kinds.Of(object).Save(object, fields);
            for (const auto& [key, value] : fields)
            {
                g_key_file_set_string(file, g, key.c_str(), value.c_str());
            }
            WriteOptional(file, g, ModelKey, object.model);
            // Two decimals are plenty, and keep the file readable.
            char number[G_ASCII_DTOSTR_BUF_SIZE];
            g_key_file_set_value(file, g, XKey, g_ascii_formatd(number, sizeof(number), "%.2f", object.x));
            g_key_file_set_value(file, g, ZKey, g_ascii_formatd(number, sizeof(number), "%.2f", object.z));
        }
        gsize length = 0;
        g_autofree char* data = g_key_file_to_data(file, &length, nullptr);
        return data ? std::string(data, length) : std::string{};
    }
}
