#include "UpdateCommands.h"

#include "DataPaths.h"
#include "ExePath.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        constexpr const char* SourceRecordPath = "source";

        std::string FirstLine(const std::string& text)
        {
            const size_t end = text.find('\n');
            return end == std::string::npos ? text : text.substr(0, end);
        }
    }

    bool IsSourceTree(const std::string& folder)
    {
        if (folder.empty())
        {
            return false;
        }
        g_autofree char* cmake = g_build_filename(folder.c_str(), "CMakeLists.txt", nullptr);
        g_autofree char* makefile = g_build_filename(folder.c_str(), "Makefile", nullptr);
        return g_file_test(cmake, G_FILE_TEST_IS_REGULAR) && g_file_test(makefile, G_FILE_TEST_IS_REGULAR);
    }

    std::string FindSourceTree()
    {
        const std::string record = ShareDataFile(SourceRecordPath);
        if (!record.empty())
        {
            g_autofree char* contents = nullptr;
            if (g_file_get_contents(record.c_str(), &contents, nullptr, nullptr))
            {
                const std::string folder = FirstLine(contents);
                if (IsSourceTree(folder))
                {
                    return folder;
                }
            }
        }
        const std::string exe = ExecutablePath();
        if (exe.empty())
        {
            return {};
        }
        g_autofree char* binFolder = g_path_get_dirname(exe.c_str());
        g_autofree char* above = g_build_filename(binFolder, "..", nullptr);
        g_autofree char* canonical = g_canonicalize_filename(above, nullptr);
        return IsSourceTree(canonical) ? std::string(canonical) : std::string();
    }

    std::vector<std::string> ArchiveCommand(const std::string& sourceFolder, const std::string& archive)
    {
        return {"tar", "-czf", archive, "-C", sourceFolder, "--exclude=./build", "--exclude=./build-*", "--exclude=./.git", "--exclude=./.cache", "--exclude=./dist",
            "--exclude=./gibson-out", "."};
    }

    std::vector<std::string> ApplyCommand(const std::string& script, const std::string& archive, const std::string& sourceFolder,
        const std::string& sender, const std::string& unit, bool haveSystemdRun)
    {
#ifdef _WIN32
        // MSYS's bash, each argument passed as it is (no shell parses them).
        // It outlives this Gibson: gibson-supervisor keeps only Gibson itself in
        // its job, so the installer is left running when Gibson restarts.
        (void)haveSystemdRun;
        (void)unit;
        return {"bash", script, archive, sourceFolder, sender};
#elif defined(__APPLE__)
        // No systemd-run or setsid(1): the launchd agent abandons its process
        // group (AbandonProcessGroup), so the installer outlives the restart.
        (void)haveSystemdRun;
        (void)unit;
        return {"bash", script, archive, sourceFolder, sender};
#else
        std::vector<std::string> command;
        if (haveSystemdRun)
        {
            command = {"systemd-run", "--user", "--collect", "--quiet", "--unit=" + unit, "--"};
        }
        else
        {
            command = {"setsid", "--fork"};
        }
        command.insert(command.end(), {"bash", script, archive, sourceFolder, sender});
        return command;
#endif
    }

    bool InstallLogEnded(const std::string& added)
    {
        return added.find("\ndone\n") != std::string::npos || added.rfind("done\n", 0) == 0 || added.find("FAILED:") != std::string::npos;
    }
}
