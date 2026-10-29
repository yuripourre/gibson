#include "Navigation.h"

#include <gio/gio.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // Tab completion looks at no more than this many children.
        constexpr int MaxCompletionScan = 2000;
    }

    std::vector<Folder> AncestorChain(const std::string& uri, const std::string& name, const std::string& home)
    {
        g_autoptr(GFile) homeDir = g_file_new_for_path(home.c_str());
        std::vector<Folder> chain;
        bool isHome = false;
        GFile* file = g_file_new_for_uri(uri.c_str());
        while (file != nullptr)
        {
            g_autofree char* fileUri = g_file_get_uri(file);
            GFile* parent = g_file_get_parent(file);
            Folder folder{fileUri, {}};
            if (g_file_equal(file, homeDir))
            {
                // Under Home the chain stops there; ParentStack climbs further.
                folder.name = "Home";
                isHome = chain.empty();
                g_clear_object(&parent);
            }
            else if (parent == nullptr)
            {
                g_autofree char* parseName = g_file_get_parse_name(file);
                folder.name = g_file_has_uri_scheme(file, "file") ? "/" : parseName;
            }
            else
            {
                g_autofree char* base = g_file_get_basename(file);
                g_autofree char* display = g_filename_display_name(base);
                folder.name = display;
            }
            chain.push_back(std::move(folder));
            g_object_unref(file);
            file = parent;
        }
        std::reverse(chain.begin(), chain.end());
        if (!name.empty() && !isHome && !chain.empty())
        {
            chain.back().name = name;
        }
        return chain;
    }

    std::vector<Folder> ParentStack(const std::vector<Folder>& stack, const std::string& home)
    {
        if (stack.size() <= 1)
        {
            return stack;
        }
        if (stack.size() > 2)
        {
            return {stack.begin(), stack.end() - 1};
        }
        std::vector<Folder> up{stack.front()};
        g_autoptr(GFile) file = g_file_new_for_uri(stack.back().uri.c_str());
        if (g_autoptr(GFile) parent = g_file_get_parent(file))
        {
            g_autofree char* uri = g_file_get_uri(parent);
            for (Folder& folder : AncestorChain(uri, {}, home))
            {
                up.push_back(std::move(folder));
            }
        }
        return up;
    }

    std::string CommonPrefix(const std::string& a, const std::string& b)
    {
        const auto end = std::mismatch(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(std::min(a.size(), b.size())), b.begin()).first;
        std::string prefix(a.begin(), end);
        while (!prefix.empty() && !g_utf8_validate(prefix.c_str(), static_cast<gssize>(prefix.size()), nullptr))
        {
            prefix.pop_back();
        }
        return prefix;
    }

    std::optional<std::string> CompleteFolderPath(const std::string& text, const std::string& cwd)
    {
        const auto slash = text.rfind('/');
        const std::string dir = slash == std::string::npos ? "" : text.substr(0, slash + 1);
        const std::string stem = slash == std::string::npos ? text : text.substr(slash + 1);

        std::string where = dir.empty() ? "." : dir;
        if (where[0] == '~')
        {
            g_autofree char* expanded = g_build_filename(g_get_home_dir(), where.c_str() + 1, nullptr);
            where = expanded;
        }
        g_autoptr(GFile) folder = g_file_new_for_commandline_arg_and_cwd(where.c_str(), cwd.c_str());
        g_autoptr(GFileEnumerator) children = g_file_enumerate_children(folder,
            G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_TYPE, G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
        if (children == nullptr)
        {
            return std::nullopt;
        }
        std::optional<std::string> shared;
        int matches = 0;
        for (int scanned = 0; scanned < MaxCompletionScan; ++scanned)
        {
            GFileInfo* info = nullptr;
            if (!g_file_enumerator_iterate(children, &info, nullptr, nullptr, nullptr) || info == nullptr)
            {
                break;
            }
            const char* name = g_file_info_get_name(info);
            if (g_file_info_get_file_type(info) != G_FILE_TYPE_DIRECTORY || !g_str_has_prefix(name, stem.c_str()) ||
                (name[0] == '.' && (stem.empty() || stem[0] != '.')))
            {
                continue;
            }
            ++matches;
            shared = shared ? CommonPrefix(*shared, name) : std::string(name);
        }
        if (!shared)
        {
            return std::nullopt;
        }
        return dir + *shared + (matches == 1 ? "/" : "");
    }
}
