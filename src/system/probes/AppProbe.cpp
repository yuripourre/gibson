#include "AppProbe.h"

#include "CgroupParsers.h"
#include "ProcessParsers.h"
#include "Text.h"

namespace Gibson
{
    namespace
    {
        // How many executables to look at when hunting an AppImage icon.
        constexpr int MaxIconPids = 8;

        // A desktop id with no domain, or a path, has no installed launcher
        // (an AppImage started by name, or by the path of its binary).
        bool MayLackDesktopIcon(std::string_view id)
        {
            return !id.empty() && (id.find('/') != std::string_view::npos || id.find('.') == std::string_view::npos);
        }

        // The one command running in this terminal's sessions, or empty when
        // they disagree (a shell, sitting idle, does not count as a command).
        std::string ForegroundOf(const HostFiles& files, const std::string& unitDir)
        {
            std::string command;
            for (const std::string& name : files.List(unitDir))
            {
                if (!name.starts_with("vte-spawn-") || !name.ends_with(".scope"))
                {
                    continue;
                }
                const std::string scope = unitDir + name + "/";
                std::vector<ProcessStat> processes;
                for (const std::string& pid : Lines(files.Read(scope + "cgroup.procs")))
                {
                    if (pid.empty())
                    {
                        continue;
                    }
                    processes.push_back({pid, files.Read("/proc/" + pid + "/comm"), files.Read("/proc/" + pid + "/stat"), files.Link("/proc/" + pid + "/exe")});
                }
                const std::string foreground = ForegroundCommand(processes);
                if (foreground.empty())
                {
                    continue;
                }
                if (!command.empty() && command != foreground)
                {
                    return {};
                }
                command = foreground;
            }
            return command;
        }

        // The AppImage icon of a process in this unit, symlinks followed.
        std::string IconFileOf(const HostFiles& files, const std::string& unitDir)
        {
            int looked = 0;
            for (const std::string& pid : Lines(files.Read(unitDir + "cgroup.procs")))
            {
                if (pid.empty())
                {
                    continue;
                }
                if (looked == MaxIconPids)
                {
                    break;
                }
                ++looked;
                const std::string icon = AppImageDirIcon(files.Resolve("/proc/" + pid + "/exe"));
                if (!icon.empty() && files.Exists(icon))
                {
                    return files.Resolve(icon);
                }
            }
            return {};
        }
    }

#ifndef _WIN32
    void AppProbe::Read(SystemSample& sample)
    {
        for (const char* slice : {"app.slice/", "session.slice/"})
        {
            const std::string dir = m_manager + slice;
            for (const std::string& name : m_files.List(dir))
            {
                if (sample.units.size() >= MaxUnits)
                {
                    return;
                }
                // Commands show as commands.
                if (name.starts_with("gibson-cmd-") || !(name.ends_with(".scope") || name.ends_with(".service") || name.ends_with(".slice")))
                {
                    continue;
                }
                const std::string path = dir + name + "/";
                const int processes = static_cast<int>(ToNumber(m_files.Read(path + "pids.current")));
                if (processes == 0)
                {
                    continue;
                }
                SystemSample::Unit unit{name, ValueOf(m_files.Read(path + "cpu.stat"), "usage_usec"),
                    static_cast<double>(ToNumber(m_files.Read(path + "memory.current"))), processes, {}, {}};
                // A terminal is a slice; each of its sessions is a vte-spawn scope.
                if (name.ends_with(".slice"))
                {
                    unit.foreground = ForegroundOf(m_files, path);
                }
                if (MayLackDesktopIcon(AppDesktopId(name)))
                {
                    unit.iconFile = IconFileOf(m_files, path);
                }
                sample.units.push_back(std::move(unit));
            }
        }
    }
#endif
}
