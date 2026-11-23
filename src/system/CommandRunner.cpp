#include "CommandRunner.h"

#include "CommandLaunch.h"
#include "Text.h"

#include <glib/gstdio.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <tuple>
#ifndef _WIN32
#include <unistd.h>
#else
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include "WinPort.h"
#endif
#include <vector>

namespace Gibson
{
    namespace
    {
        // A command whose scope never shows up has failed to start.
        constexpr gint64 StartTimeoutUs = 20 * G_USEC_PER_SEC;
    }

    CommandRunner::CommandRunner(std::string terminal)
        : m_terminal{std::move(terminal)}
#ifndef _WIN32
        , m_cgroupBase{CgroupBase(ReadText("/proc/self/cgroup"), getuid())}
#endif
    {
        g_autofree char* dir = g_build_filename(g_get_user_runtime_dir(), "gibson", nullptr);
        m_exitDir = dir;
        g_mkdir_with_parents(dir, 0700);
        // Exit codes from a previous session belong to commands we no longer track.
        if (GDir* listing = g_dir_open(dir, 0, nullptr))
        {
            while (const char* name = g_dir_read_name(listing))
            {
                if (g_str_has_suffix(name, ".exit"))
                {
                    g_autofree char* path = g_build_filename(dir, name, nullptr);
                    g_unlink(path);
                }
            }
            g_dir_close(listing);
        }
        g_autoptr(GFile) file = g_file_new_for_path(dir);
        m_monitor = g_file_monitor_directory(file, G_FILE_MONITOR_NONE, nullptr, nullptr);
        if (m_monitor)
        {
            g_signal_connect(m_monitor, "changed", G_CALLBACK(&CommandRunner::OnExitFile), this);
        }
    }

    CommandRunner::~CommandRunner()
    {
        if (m_monitor)
        {
            g_signal_handlers_disconnect_by_data(m_monitor, this);
            g_object_unref(m_monitor);
        }
    }

    std::string CommandRunner::Run(const std::string& id, const std::string& name, const std::string& command,
        const std::string& cwd, GAppLaunchContext* context)
    {
        if (const CommandState* state = State(id); state && state->Active())
        {
            return Reopen(id, context);
        }

        const gint64 now = g_get_real_time();
        const std::string unit = "gibson-cmd-" + id + "-" + std::to_string(now / 1000);
        const std::string exitPath = m_exitDir + "/" + unit + ".exit";
        const std::string directory = cwd.empty() ? g_get_home_dir() : cwd;

        const std::string script = CommandScript(directory, command, exitPath, name);
        std::string parseError;
        const auto args = LaunchArgv(m_terminal, unit, ChooseShell(g_getenv("SHELL")), script, parseError, m_tmux);
        if (!args)
        {
            return "bad terminal setting: " + parseError;
        }
        if (std::string spawnError = Spawn(*args, directory, context); !spawnError.empty())
        {
            return spawnError;
        }

        CommandState state;
        state.unit = unit;
        state.startedAt = now;
        state.inTmux = m_tmux;
        m_states[id] = state;
        m_cpu.erase(unit);
        std::cout << "command " << id << " started as " << unit << std::endl;
        Notify(id);
        return {};
    }

    std::string CommandRunner::Spawn(const std::vector<std::string>& args, const std::string& directory, GAppLaunchContext* context)
    {
        std::vector<const char*> argv;
        for (const std::string& arg : args)
        {
            argv.push_back(arg.c_str());
        }
        argv.push_back(nullptr);
        g_autoptr(GError) error = nullptr;

        g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_NONE);
        g_subprocess_launcher_set_cwd(launcher, directory.c_str());
        // An activation token lets the new terminal window take focus.
        if (context)
        {
            if (g_autofree char* token = g_app_launch_context_get_startup_notify_id(context, nullptr, nullptr))
            {
                g_subprocess_launcher_setenv(launcher, "XDG_ACTIVATION_TOKEN", token, TRUE);
                g_subprocess_launcher_setenv(launcher, "DESKTOP_STARTUP_ID", token, TRUE);
            }
        }
        GSubprocess* process = g_subprocess_launcher_spawnv(launcher, argv.data(), &error);
        if (process == nullptr)
        {
            return error->message;
        }
        // Reap the terminal client (most hand the window to a running instance and exit).
        g_subprocess_wait_async(process, nullptr, [](GObject* source, GAsyncResult* result, gpointer) {
            g_subprocess_wait_finish(G_SUBPROCESS(source), result, nullptr);
            g_object_unref(source);
        }, nullptr);
        return {};
    }

    std::string CommandRunner::Reopen(const std::string& id, GAppLaunchContext* context)
    {
        constexpr const char* AlreadyRunning = "already running";
        const CommandState* state = State(id);
        if (state == nullptr || !state->Active() || !state->inTmux)
        {
            return AlreadyRunning;
        }
#ifdef _WIN32
        (void)context;
        return AlreadyRunning;
#else
        // How many clients the session has: none once its window was closed.
        const std::string target = "=" + state->unit;
        const char* query[] = {"tmux", "-L", TmuxSocket, "display-message", "-p", "-t", target.c_str(), "#{session_attached}", nullptr};
        g_autofree char* out = nullptr;
        gint status = 0;
        if (!g_spawn_sync(nullptr, const_cast<char**>(query), nullptr, static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL), nullptr, nullptr, &out,
                nullptr, &status, nullptr) ||
            !g_spawn_check_wait_status(status, nullptr) || out == nullptr || g_ascii_strtoll(out, nullptr, 10) != 0)
        {
            return AlreadyRunning;
        }
        std::string parseError;
        const auto args = ReattachArgv(m_terminal, state->unit, parseError);
        if (!args)
        {
            return "bad terminal setting: " + parseError;
        }
        const std::string error = Spawn(*args, g_get_home_dir(), context);
        if (error.empty())
        {
            std::cout << "command " << id << " reopened in " << state->unit << std::endl;
        }
        return error;
#endif
    }

    const CommandState* CommandRunner::State(const std::string& id) const
    {
        auto it = m_states.find(id);
        return it == m_states.end() ? nullptr : &it->second;
    }

    bool CommandRunner::AnyActive() const
    {
        for (const auto& [id, state] : m_states)
        {
            if (state.Active())
            {
                return true;
            }
        }
        return false;
    }

    bool CommandRunner::ReadExit(CommandState& state)
    {
        const std::string path = m_exitDir + "/" + state.unit + ".exit";
        const std::optional<int> code = ParseExitCode(ReadText(path));
        if (!code)
        {
            return false;
        }
        state.exitCode = *code;
        state.status = CommandState::Status::Exited;
        state.endedAt = g_get_real_time();
        g_unlink(path.c_str());
        return true;
    }

    void CommandRunner::OnExitFile(GFileMonitor*, GFile* file, GFile*, GFileMonitorEvent event, gpointer data)
    {
        if (event != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT && event != G_FILE_MONITOR_EVENT_CREATED)
        {
            return;
        }
        auto* self = static_cast<CommandRunner*>(data);
        g_autofree char* name = g_file_get_basename(file);
        for (auto& [id, state] : self->m_states)
        {
            if (state.Active() && name && state.unit + ".exit" == name && self->ReadExit(state))
            {
                std::cout << "command " << id << " exited with " << state.exitCode << std::endl;
                self->Notify(id);
                return;
            }
        }
    }

    void CommandRunner::Sample()
    {
        const gint64 now = g_get_real_time();
        for (auto& [id, state] : m_states)
        {
            if (!state.Active())
            {
                continue;
            }
            // The exit file is watched, but a missed event must not leave it running forever.
            if (ReadExit(state))
            {
                Notify(id);
                continue;
            }
#ifdef _WIN32
            const std::string pidPath = m_exitDir + "/" + state.unit + ".pid";
            const std::string pidText = ReadText(pidPath);
            const DWORD root = static_cast<DWORD>(ToNumber(pidText));
            if (root == 0)
            {
                if (state.status == CommandState::Status::Running || now - state.startedAt > StartTimeoutUs)
                {
                    state.status = CommandState::Status::Closed;
                    state.endedAt = now;
                    state.processes = 0;
                    state.sockets.clear();
                    Notify(id);
                }
                continue;
            }
            const auto before = std::tuple{state.status, static_cast<int>(state.memoryBytes / 1e6), static_cast<int>(state.cpuPercent),
                state.processes, state.sockets.size()};
            state.status = CommandState::Status::Running;
            state.memoryBytes = 0;
            state.processes = 0;
            state.sockets.clear();
            uint64_t cpu = 0;
            const HANDLE listing = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (listing != INVALID_HANDLE_VALUE)
            {
                std::vector<DWORD> tree{root};
                PROCESSENTRY32W entry{};
                entry.dwSize = sizeof(entry);
                bool grew = true;
                while (grew)
                {
                    grew = false;
                    for (BOOL more = Process32FirstW(listing, &entry); more; more = Process32NextW(listing, &entry))
                    {
                        if (std::find(tree.begin(), tree.end(), entry.th32ProcessID) != tree.end())
                        {
                            continue;
                        }
                        if (std::find(tree.begin(), tree.end(), entry.th32ParentProcessID) != tree.end())
                        {
                            tree.push_back(entry.th32ProcessID);
                            grew = true;
                        }
                    }
                }
                CloseHandle(listing);
                for (const DWORD pid : tree)
                {
                    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
                    if (process == nullptr)
                    {
                        continue;
                    }
                    PROCESS_MEMORY_COUNTERS_EX memory{};
                    memory.cb = sizeof(memory);
                    if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
                    {
                        state.memoryBytes += static_cast<double>(memory.WorkingSetSize);
                    }
                    FILETIME created{};
                    FILETIME exited{};
                    FILETIME kernel{};
                    FILETIME user{};
                    if (GetProcessTimes(process, &created, &exited, &kernel, &user))
                    {
                        ULARGE_INTEGER kernelTicks{};
                        ULARGE_INTEGER userTicks{};
                        kernelTicks.LowPart = kernel.dwLowDateTime;
                        kernelTicks.HighPart = kernel.dwHighDateTime;
                        userTicks.LowPart = user.dwLowDateTime;
                        userTicks.HighPart = user.dwHighDateTime;
                        constexpr unsigned HundredNsPerUsec = 10;
                        cpu += (kernelTicks.QuadPart + userTicks.QuadPart) / HundredNsPerUsec;
                    }
                    CloseHandle(process);
                    state.processes += 1;
                    state.sockets.insert(pid);
                }
            }
            auto [last, lastTime] = m_cpu.count(state.unit) ? m_cpu[state.unit] : std::pair<uint64_t, gint64>{cpu, now};
            state.cpuPercent = CpuPercent(cpu, last, now, lastTime);
            m_cpu[state.unit] = {cpu, now};
#else
            const std::string cgroup = m_cgroupBase + state.unit + ".scope/";
            if (!g_file_test(cgroup.c_str(), G_FILE_TEST_IS_DIR))
            {
                if (state.status == CommandState::Status::Running || now - state.startedAt > StartTimeoutUs)
                {
                    state.status = CommandState::Status::Closed;
                    state.endedAt = now;
                    state.processes = 0;
                    state.sockets.clear();
                    Notify(id);
                }
                continue;
            }

            const auto before = std::tuple{state.status, static_cast<int>(state.memoryBytes / 1e6), static_cast<int>(state.cpuPercent),
                state.processes, state.sockets.size()};
            state.status = CommandState::Status::Running;
            // Anonymous memory is what the processes themselves hold; page cache
            // would make anything that reads files look huge.
            state.memoryBytes = static_cast<double>(ValueOf(ReadText(cgroup + "memory.stat"), "anon"));
            state.processes = static_cast<int>(ToNumber(ReadText(cgroup + "pids.current")));

            const uint64_t usage = ValueOf(ReadText(cgroup + "cpu.stat"), "usage_usec");
            auto [last, lastTime] = m_cpu.count(state.unit) ? m_cpu[state.unit] : std::pair<uint64_t, gint64>{usage, now};
            state.cpuPercent = CpuPercent(usage, last, now, lastTime);
            m_cpu[state.unit] = {usage, now};

            state.sockets.clear();
            g_auto(GStrv) pids = g_strsplit(ReadText(cgroup + "cgroup.procs").c_str(), "\n", -1);
            for (char** pid = pids; *pid && **pid; ++pid)
            {
                const std::string fdDir = std::string("/proc/") + *pid + "/fd";
                GDir* fds = g_dir_open(fdDir.c_str(), 0, nullptr);
                if (fds == nullptr)
                {
                    continue;
                }
                while (const char* fd = g_dir_read_name(fds))
                {
                    const std::string link = fdDir + "/" + fd;
                    g_autofree char* target = g_file_read_link(link.c_str(), nullptr);
                    if (const auto inode = target ? SocketInode(target) : std::nullopt)
                    {
                        state.sockets.insert(*inode);
                    }
                }
                g_dir_close(fds);
            }
#endif

            const auto after = std::tuple{state.status, static_cast<int>(state.memoryBytes / 1e6), static_cast<int>(state.cpuPercent),
                state.processes, state.sockets.size()};
            if (before != after)
            {
                Notify(id);
            }
        }
    }

    void CommandRunner::Notify(const std::string& id)
    {
        if (m_changed)
        {
            m_changed(id);
        }
    }
}
