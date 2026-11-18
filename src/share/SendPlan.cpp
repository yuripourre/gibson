#include "SendPlan.h"

#include "Names.h"
#include "ShareFs.h"

#include <dirent.h>
#include <sys/stat.h>
#ifdef _WIN32
#include "WinPort.h"
#endif

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    void PlanPath(const std::string& path, const std::string& folder, int depth, SendPlan& plan)
    {
        struct stat info;
        g_autofree char* base = g_path_get_basename(path.c_str());
        const std::string name = base;
        if (lstat(path.c_str(), &info) != 0 || !ValidFileName(name) || plan.files >= MaxFilesPerSend)
        {
            ++plan.skipped;
            return;
        }
        if (S_ISREG(info.st_mode))
        {
            plan.ops.push_back({false, folder, name, path, static_cast<uint64_t>(info.st_size)});
            plan.bytes += static_cast<uint64_t>(info.st_size);
            ++plan.files;
        }
        else if (S_ISDIR(info.st_mode) && depth < MaxFolderDepth)
        {
            plan.ops.push_back({true, folder, name, path, 0});
            const std::string inside = folder.empty() ? name : folder + "/" + name;
            if (DIR* dir = opendir(path.c_str()))
            {
                std::vector<std::string> children;
                while (const dirent* entry = readdir(dir))
                {
                    const std::string child = entry->d_name;
                    if (child != "." && child != "..")
                    {
                        children.push_back(child);
                    }
                }
                closedir(dir);
                std::sort(children.begin(), children.end());
                for (const std::string& child : children)
                {
                    PlanPath(path + "/" + child, inside, depth + 1, plan);
                }
            }
        }
        else
        {
            // Links, devices and the like are not sent.
            ++plan.skipped;
        }
    }

    std::string LabelFor(const std::vector<std::string>& paths)
    {
        g_autofree char* base = g_path_get_basename(paths.front().c_str());
        const std::string first = SanitizeText(base, MaxNameBytes);
        return paths.size() == 1 ? first : first + " and " + std::to_string(paths.size() - 1) + " more";
    }
}
