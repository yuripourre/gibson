#include "Thumbnails.h"

#include "Untrusted.h"

#ifndef _WIN32
#include <gio/gdesktopappinfo.h>
#endif

#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr goffset MaxDirectImageSize = 8 * 1024 * 1024;

        bool IsEnvAssignment(const char* arg)
        {
            const char* equals = std::strchr(arg, '=');
            return equals != nullptr && equals != arg;
        }

        void StoreIconOnEntry(Entry& entry, GIcon* icon)
        {
            if (icon == nullptr)
            {
                return;
            }
            if (G_IS_FILE_ICON(icon))
            {
                g_autofree char* iconPath = g_file_get_path(g_file_icon_get_file(G_FILE_ICON(icon)));
                entry.thumb = iconPath ? iconPath : "";
                return;
            }
            g_autofree char* serialized = g_icon_to_string(icon);
            entry.icon = serialized ? serialized : "";
        }

        // A new reference, or null.
        GAppInfo* ShownAppForProgram(std::string_view program)
        {
            if (program.empty())
            {
                return nullptr;
            }
            // The list owns a reference to every app (each holding its whole
            // .desktop file), so they all go with it.
            g_autolist(GAppInfo) apps = g_app_info_get_all();
            for (GList* link = apps; link != nullptr; link = link->next)
            {
                GAppInfo* app = G_APP_INFO(link->data);
                const char* executable = g_app_info_get_executable(app);
                if (executable == nullptr)
                {
                    continue;
                }
                g_autofree char* base = g_path_get_basename(executable);
                if (base == nullptr || program != base)
                {
                    continue;
                }
                if (g_app_info_should_show(app))
                {
                    return G_APP_INFO(g_object_ref(app));
                }
            }
            return nullptr;
        }
    }

    std::string ThumbnailFor(GFileInfo* info, GFile* file)
    {
        const char* thumb = g_file_info_get_attribute_byte_string(info, G_FILE_ATTRIBUTE_THUMBNAIL_PATH);
        if (thumb != nullptr && g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_THUMBNAIL_IS_VALID))
        {
            return thumb;
        }
        g_autofree char* path = g_file_get_path(file);
        // What another computer sent is never opened here to be drawn: only
        // a thumbnail the system made (in its own sandbox) will do.
        if (path != nullptr && FromAnotherComputer(path))
        {
            return {};
        }
        if (g_file_info_get_size(info) <= MaxDirectImageSize)
        {
            return path ? path : "";
        }
        return {};
    }

    void FillAppIcon(Entry& entry, GFile* file)
    {
        g_autofree char* path = g_file_get_path(file);
        if (path == nullptr || FromAnotherComputer(path))
        {
            return;
        }
#ifdef _WIN32
        (void)entry;
        return;
#else
        g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new_from_filename(path);
        StoreIconOnEntry(entry, app ? g_app_info_get_icon(G_APP_INFO(app)) : nullptr);
#endif
    }

    std::string CommandProgramBasename(std::string_view command)
    {
        if (command.empty())
        {
            return {};
        }
        gint argc = 0;
        g_auto(GStrv) argv = nullptr;
        g_autoptr(GError) error = nullptr;
        if (!g_shell_parse_argv(std::string(command).c_str(), &argc, &argv, &error))
        {
            return {};
        }
        for (int i = 0; i < argc; ++i)
        {
            if (IsEnvAssignment(argv[i]))
            {
                continue;
            }
            g_autofree char* base = g_path_get_basename(argv[i]);
            return base ? base : "";
        }
        return {};
    }

    std::optional<size_t> PickCommandAppCandidate(std::string_view program,
        const std::vector<std::pair<std::string, bool>>& candidates)
    {
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            if (candidates[i].first == program && candidates[i].second)
            {
                return i;
            }
        }
        return std::nullopt;
    }

    void FillCommandAppIcon(Entry& entry, std::string_view command)
    {
        const std::string program = CommandProgramBasename(command);
        g_autoptr(GAppInfo) app = ShownAppForProgram(program);
        if (app == nullptr)
        {
            return;
        }
        StoreIconOnEntry(entry, g_app_info_get_icon(app));
    }
}
