#include "OllamaStatus.h"

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    bool OllamaListening(const SystemSnapshot& snapshot)
    {
        return std::find(snapshot.listening.begin(), snapshot.listening.end(), OllamaApiPort) != snapshot.listening.end();
    }

    bool OllamaBinaryInstalled(const HostFiles& files)
    {
        static const char* const kPaths[] = {"/usr/bin/ollama", "/usr/local/bin/ollama", "/bin/ollama"};
        for (const char* path : kPaths)
        {
            if (files.Exists(path))
            {
                return true;
            }
        }
        g_autofree char* local = g_build_filename(g_get_home_dir(), ".local", "bin", "ollama", nullptr);
        return files.Exists(local);
    }
}
