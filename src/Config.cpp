#include "Config.h"

#include <glib.h>

namespace Gibson
{
    Config Config::Load()
    {
        Config config;

        const char* desktop = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
        config.root = desktop ? desktop : g_get_home_dir();

        g_autofree char* path = g_build_filename(g_get_user_config_dir(), "gibson", "gibson.conf", nullptr);
        g_autoptr(GKeyFile) file = g_key_file_new();
        if (!g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, nullptr))
        {
            return config;
        }

        if (g_autofree char* root = g_key_file_get_string(file, "gibson", "root", nullptr))
        {
            g_autofree char* expanded = root[0] == '~' ? g_build_filename(g_get_home_dir(), root + 1, nullptr) : g_strdup(root);
            if (g_file_test(expanded, G_FILE_TEST_IS_DIR))
            {
                config.root = expanded;
            }
        }

        g_autoptr(GError) error = nullptr;
        const gboolean showHidden = g_key_file_get_boolean(file, "gibson", "show-hidden", &error);
        if (!error)
        {
            config.showHidden = showHidden;
        }
        g_clear_error(&error);

        const int maxItems = g_key_file_get_integer(file, "gibson", "max-items", &error);
        if (!error && maxItems > 0)
        {
            config.maxItems = maxItems;
        }

        return config;
    }
}
