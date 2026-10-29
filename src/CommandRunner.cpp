#include "CommandRunner.h"

#include <glib/gstdio.h>

#include <cstdlib>
#include <iostream>
#include <string_view>
#include <tuple>
#include <unistd.h>
#include <vector>

namespace Gibson
{
    namespace
    {
        // A command whose scope never shows up has failed to start.
        constexpr gint64 StartTimeoutUs = 20 * G_USEC_PER_SEC;

        std::string ReadText(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            if (!g_file_get_contents(path.c_str(), &contents, nullptr, nullptr))
            {
                return {};
            }
            return contents;
        }

        uint64_t ReadNumber(const std::string& path)
        {
            const std::string text = ReadText(path);
            return text.empty() ? 0 : std::strtoull(text.c_str(), nullptr, 10);
        }

        // "key value" lines, as in memory.stat and cpu.stat.
        uint64_t ReadKey(const std::string& path, std::string_view key)
        {
            const std::string text = ReadText(path);
            size_t at = 0;
            while (at < text.size())
            {
                const size_t end = text.find('\n', at);
                const std::string_view line(text.data() + at, (end == std::string::npos ? text.size() : end) - at);
                if (line.size() > key.size() && line.substr(0, key.size()) == key && line[key.size()] == ' ')
                {
                    return std::strtoull(line.data() + key.size() + 1, nullptr, 10);
                }
                if (end == std::string::npos)
                {
                    break;
                }
                at = end + 1;
            }
            return 0;
        }

        // Scopes made with `systemd-run --user` land in the user manager's
        // app.slice, next to (not under) Gibson's own cgroup.
        std::string CgroupBase()
        {
            const std::string self = ReadText("/proc/self/cgroup");
            const size_t path = self.find("0::");
            if (path != std::string::npos)
            {
                const std::string line = self.substr(path + 3, self.find('\n', path) - path - 3);
                const size_t user = line.find("/user@");
                const size_t service = user == std::string::npos ? user : line.find(".service", user);
                if (service != std::string::npos)
                {
                    return "/sys/fs/cgroup" + line.substr(0, service + 8) + "/app.slice/";
                }
            }
            const unsigned uid = getuid();
            return "/sys/fs/cgroup/user.slice/user-" + std::to_string(uid) + ".slice/user@" + std::to_string(uid) +
                ".service/app.slice/";
        }

        // Bash or zsh run the command (so aliases from the rc file work);
        // anything else falls back to bash, since the wrapper is POSIX shell.
        std::string Shell()
        {
            const char* shell = g_getenv("SHELL");
            g_autofree char* base = shell ? g_path_get_basename(shell) : nullptr;
            if (base && (g_str_equal(base, "bash") || g_str_equal(base, "zsh")))
            {
                return shell;
            }
            return "/bin/bash";
        }

        std::string Quote(const std::string& text)
        {
            g_autofree char* quoted = g_shell_quote(text.c_str());
            return quoted;
        }
    }

    CommandRunner::CommandRunner(std::string terminal)
        : m_terminal{std::move(terminal)}
        , m_cgroupBase{CgroupBase()}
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
            return "already running";
        }

        const gint64 now = g_get_real_time();
        const std::string unit = "gibson-cmd-" + id + "-" + std::to_string(now / 1000);
        const std::string exitPath = m_exitDir + "/" + unit + ".exit";
        const std::string directory = cwd.empty() ? g_get_home_dir() : cwd;

        // Keep the window open after the command ends, so its output can be read.
        const std::string script = "cd " + Quote(directory) + " 2>/dev/null; " + command + "\n" +
            "status=$?; echo $status > " + Quote(exitPath) + "; " +
            "printf '\\n\\033[2m[%s exited with %d. Press Enter to close.]\\033[0m' " + Quote(name) + " $status; read -r _";

        gint argc = 0;
        g_auto(GStrv) prefix = nullptr;
        g_autoptr(GError) error = nullptr;
        if (!g_shell_parse_argv(m_terminal.c_str(), &argc, &prefix, &error))
        {
            return std::string("bad terminal setting: ") + error->message;
        }
        std::vector<const char*> argv(prefix, prefix + argc);
        const std::string unitArg = "--unit=" + unit;
        const std::string shell = Shell();
        for (const char* arg : {"systemd-run", "--user", "--scope", "--quiet", "--collect", unitArg.c_str(), "--", shell.c_str(), "-ic",
                 script.c_str()})
        {
            argv.push_back(arg);
        }
        argv.push_back(nullptr);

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

        CommandState state;
        state.unit = unit;
        state.startedAt = now;
        m_states[id] = state;
        m_cpu.erase(unit);
        std::cout << "command " << id << " started as " << unit << std::endl;
        Notify(id);
        return {};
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
        const std::string text = ReadText(path);
        if (text.empty() || text.back() != '\n')
        {
            return false;
        }
        state.exitCode = std::atoi(text.c_str());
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
            state.memoryBytes = static_cast<double>(ReadKey(cgroup + "memory.stat", "anon"));
            state.processes = static_cast<int>(ReadNumber(cgroup + "pids.current"));

            const uint64_t usage = ReadKey(cgroup + "cpu.stat", "usage_usec");
            auto [last, lastTime] = m_cpu.count(state.unit) ? m_cpu[state.unit] : std::pair<uint64_t, gint64>{usage, now};
            state.cpuPercent = now > lastTime ? 100.0 * static_cast<double>(usage - last) / static_cast<double>(now - lastTime) : 0;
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
                    if (target && g_str_has_prefix(target, "socket:["))
                    {
                        state.sockets.insert(std::strtoull(target + 8, nullptr, 10));
                    }
                }
                g_dir_close(fds);
            }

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
