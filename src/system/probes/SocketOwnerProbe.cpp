#include "SocketOwnerProbe.h"

#include "CgroupParsers.h"
#include "CommandLaunch.h"
#include "ProcessParsers.h"
#include "Text.h"

#include <set>
#include <vector>

namespace Gibson
{
    namespace
    {
        struct Owner
        {
            std::string process;
            std::string app;
        };
        constexpr int MaxPpidSteps = 8;
        // The program, its folder and its arguments, kept for matching a service.
        constexpr size_t MaxCommandChars = 4096;

        std::string Trimmed(std::string_view text)
        {
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
            {
                text.remove_suffix(1);
            }
            return std::string(text);
        }

        std::string UnifiedCgroupPath(std::string_view cgroupFile)
        {
            for (const std::string& line : Lines(cgroupFile))
            {
                if (line.starts_with("0::"))
                {
                    return line.substr(3);
                }
            }
            return std::string(cgroupFile);
        }

        std::string AppForPid(const HostFiles& files, const std::string& pid)
        {
            std::string path = UnifiedCgroupPath(files.Read("/proc/" + pid + "/cgroup"));
            std::string app = ParentAppUnit(path);
            if (!app.empty())
            {
                return app;
            }
            std::string current = pid;
            for (int step = 0; step < MaxPpidSteps; ++step)
            {
                const std::string stat = files.Read("/proc/" + current + "/stat");
                const std::string parent = Ppid(stat);
                if (parent.empty() || parent == "0")
                {
                    break;
                }
                current = parent;
                path = UnifiedCgroupPath(files.Read("/proc/" + current + "/cgroup"));
                app = ParentAppUnit(path);
                if (!app.empty())
                {
                    return app;
                }
            }
            return {};
        }

        void WalkUnits(const HostFiles& files, const std::string& dir, const std::string& parentApp, std::map<std::string, std::string>& pidToApp)
        {
            for (const std::string& name : files.List(dir))
            {
                if (name.starts_with("gibson-cmd-"))
                {
                    continue;
                }
                if (!name.ends_with(".scope") && !name.ends_with(".service") && !name.ends_with(".slice"))
                {
                    continue;
                }
                const std::string path = dir + name + "/";
                const std::string app = parentApp.empty() ? name : parentApp;
                for (const std::string& pid : Lines(files.Read(path + "cgroup.procs")))
                {
                    if (!pid.empty())
                    {
                        pidToApp[pid] = app;
                    }
                }
                if (name.ends_with(".slice"))
                {
                    WalkUnits(files, path, app, pidToApp);
                }
            }
        }

        std::map<std::string, std::string> SessionPids(const HostFiles& files, const std::string& manager)
        {
            std::map<std::string, std::string> pidToApp;
            WalkUnits(files, manager + "app.slice/", {}, pidToApp);
            WalkUnits(files, manager + "session.slice/", {}, pidToApp);
            return pidToApp;
        }

        bool ScanPid(const HostFiles& files, const std::string& pid, const std::string& app, uint64_t inode, Owner& out)
        {
            const std::string fdDir = "/proc/" + pid + "/fd";
            for (const std::string& fd : files.List(fdDir))
            {
                const std::string target = files.Link(fdDir + "/" + fd);
                if (const auto found = SocketInode(target); found && *found == inode)
                {
                    out.process = Trimmed(files.Read("/proc/" + pid + "/comm"));
                    out.app = app.empty() ? AppForPid(files, pid) : app;
                    return true;
                }
            }
            return false;
        }

        bool IsPid(const std::string& name)
        {
            return !name.empty() && name.find_first_not_of("0123456789") == std::string::npos;
        }

        // The program, the folder it was started in, and its arguments, one line.
        std::string ListenerCommand(const HostFiles& files, const std::string& pid, const std::string& exe)
        {
            std::string args = files.Read("/proc/" + pid + "/cmdline");
            for (char& c : args)
            {
                if (c == '\0')
                {
                    c = ' ';
                }
            }
            while (!args.empty() && (args.back() == ' ' || args.back() == '\n' || args.back() == '\r'))
            {
                args.pop_back();
            }
            const std::string cwd = files.Link("/proc/" + pid + "/cwd");
            std::string command = exe;
            if (!cwd.empty())
            {
                if (!command.empty())
                {
                    command += ' ';
                }
                command += cwd;
            }
            if (!args.empty())
            {
                if (!command.empty())
                {
                    command += ' ';
                }
                command += args;
            }
            if (command.size() > MaxCommandChars)
            {
                command.resize(MaxCommandChars);
            }
            return command;
        }

        struct HeldListener
        {
            std::string process;
            std::string command;
        };

        // Walks the fds of each of `pids` once, naming the process that holds
        // each of `wanted`; what is found leaves `wanted`.
        void FindHolders(const HostFiles& files, const std::vector<std::string>& pids, std::set<uint64_t>& wanted, std::map<uint64_t, HeldListener>& found)
        {
            for (const std::string& pid : pids)
            {
                if (wanted.empty())
                {
                    return;
                }
                const std::string fdDir = "/proc/" + pid + "/fd";
                for (const std::string& fd : files.List(fdDir))
                {
                    const auto inode = SocketInode(files.Link(fdDir + "/" + fd));
                    if (inode && wanted.count(*inode))
                    {
                        const std::string exe = files.Link("/proc/" + pid + "/exe");
                        const std::string process = ProcessName(files.Read("/proc/" + pid + "/comm"), exe);
                        if (!process.empty())
                        {
                            found[*inode] = {process, ListenerCommand(files, pid, exe)};
                            wanted.erase(*inode);
                        }
                    }
                }
            }
        }
    }

#ifndef _WIN32
    void SocketOwnerProbe::NameListeners(SystemSample& sample)
    {
        std::set<uint64_t> live;
        for (const ListenSocket& listener : sample.listeners)
        {
            live.insert(listener.inode);
        }
        std::erase_if(m_listeners, [&](const auto& entry) { return !live.count(entry.first); });

        std::set<uint64_t> wanted;
        for (const ListenSocket& listener : sample.listeners)
        {
            if (listener.inode != 0 && !m_listeners.count(listener.inode))
            {
                wanted.insert(listener.inode);
            }
        }
        if (!wanted.empty())
        {
            // The session's processes first, then every other one there is.
            const std::map<std::string, std::string> sessionPids = SessionPids(m_files, m_manager);
            std::vector<std::string> pids;
            for (const auto& [pid, app] : sessionPids)
            {
                pids.push_back(pid);
            }
            for (const std::string& name : m_files.List("/proc"))
            {
                if (IsPid(name) && !sessionPids.count(name))
                {
                    pids.push_back(name);
                }
            }
            std::map<uint64_t, HeldListener> found;
            FindHolders(m_files, pids, wanted, found);
            for (const auto& [inode, held] : found)
            {
                m_listeners[inode] = {held.process, {}, held.command};
            }
            // The rest belong to processes whose files we cannot read.
            if (!wanted.empty())
            {
                const std::string passwd = m_files.Read("/etc/passwd");
                for (const ListenSocket& listener : sample.listeners)
                {
                    if (wanted.count(listener.inode))
                    {
                        const std::string name = UserName(passwd, listener.uid);
                        m_listeners[listener.inode] = {{}, name.empty() ? "uid " + std::to_string(listener.uid) : name};
                    }
                }
            }
        }

        sample.listenerOwners.clear();
        for (const ListenSocket& listener : sample.listeners)
        {
            const auto owner = m_listeners.find(listener.inode);
            if (owner == m_listeners.end())
            {
                continue;
            }
            // A port held over IPv4 and IPv6: a process's name beats a user's.
            ListenerOwner& held = sample.listenerOwners[listener.port];
            if (held.process.empty() && (!owner->second.process.empty() || held.user.empty()))
            {
                held = owner->second;
            }
        }
    }

    void SocketOwnerProbe::Read(SystemSample& sample)
    {
        std::set<uint64_t> live;
        for (const Socket& socket : sample.sockets)
        {
            if (socket.inode != 0)
            {
                live.insert(socket.inode);
            }
        }
        for (auto it = m_owners.begin(); it != m_owners.end();)
        {
            if (!live.count(it->first))
            {
                it = m_owners.erase(it);
            }
            else
            {
                ++it;
            }
        }

        std::vector<uint64_t> missing;
        for (const Socket& socket : sample.sockets)
        {
            if (socket.inode != 0 && !m_owners.count(socket.inode))
            {
                missing.push_back(socket.inode);
            }
        }
        if (!missing.empty())
        {
            const std::map<std::string, std::string> pids = SessionPids(m_files, m_manager);
            for (const uint64_t inode : missing)
            {
                Owner owner;
                bool found = false;
                for (const auto& [pid, app] : pids)
                {
                    if (ScanPid(m_files, pid, app, inode, owner))
                    {
                        found = true;
                        break;
                    }
                }
                if (found)
                {
                    m_owners[inode] = {owner.process, owner.app};
                }
            }
        }

        for (Socket& socket : sample.sockets)
        {
            if (const auto owner = m_owners.find(socket.inode); owner != m_owners.end())
            {
                socket.process = owner->second.first;
                socket.app = owner->second.second;
            }
            else
            {
                socket.process.clear();
                socket.app.clear();
            }
        }
        NameListeners(sample);
    }
#endif
}
