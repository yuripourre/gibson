#pragma once

#include <gio/gio.h>

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    struct CommandState
    {
        enum class Status
        {
            // Launched; the terminal has not started it yet.
            Starting,
            Running,
            // Finished with `exitCode`.
            Exited,
            // The terminal went away (closed, or never started it).
            Closed,
        };

        Status status{Status::Starting};
        std::string unit;
        // Started in a tmux session (named `unit`), which outlives its window.
        bool inTmux{};
        // Wall-clock microseconds.
        gint64 startedAt{};
        gint64 endedAt{};
        int exitCode{-1};
        // The whole process tree, from its cgroup.
        double memoryBytes{};
        double cpuPercent{};
        int processes{};
        // Inodes of the tree's sockets, to find its connections.
        std::set<uint64_t> sockets;

        bool Active() const { return status == Status::Starting || status == Status::Running; }
    };

    // Runs command objects in the user's terminal, each inside its own
    // systemd user scope:
    //
    //   <terminal> systemd-run --user --scope --unit=gibson-cmd-… -- $SHELL -ic '…'
    //
    // The scope's cgroup gives the memory, CPU and processes of everything the
    // command starts, and the wrapped command writes its exit code to
    // $XDG_RUNTIME_DIR/gibson/<unit>.exit, which is watched (not polled).
    class CommandRunner
    {
    public:
        // `terminal` is the command prefix that runs argv in a new terminal,
        // e.g. "ptyxis --".
        explicit CommandRunner(std::string terminal);
        // Run commands in a tmux session, so a browser can attach to the terminal.
        void SetTmux(bool inTmux) { m_tmux = inTmux; }
        ~CommandRunner();

        // Empty on success, else why it could not start. A command already
        // running is reopened in a new window instead, when it can be (Reopen).
        std::string Run(const std::string& id, const std::string& name, const std::string& command, const std::string& cwd,
            GAppLaunchContext* context);

        // A new window on a running command whose window was closed: its tmux
        // session is still there, with no client. Empty on success, else
        // "already running" (still in a window, or not in tmux) or why the
        // terminal could not start.
        std::string Reopen(const std::string& id, GAppLaunchContext* context);

        const CommandState* State(const std::string& id) const;
        const std::map<std::string, CommandState>& States() const { return m_states; }
        bool AnyActive() const;

        // Re-reads the cgroups of active commands (about once a second).
        void Sample();

        // Fires on the main thread whenever a command's state changes.
        void SetChanged(std::function<void(const std::string& id)> changed) { m_changed = std::move(changed); }

    private:
        static void OnExitFile(GFileMonitor* monitor, GFile* file, GFile* other, GFileMonitorEvent event, gpointer data);
        bool ReadExit(CommandState& state);
        void Notify(const std::string& id);
        // Starts the terminal `args` from `directory`; empty on success, else why not.
        static std::string Spawn(const std::vector<std::string>& args, const std::string& directory, GAppLaunchContext* context);

        std::string m_terminal;
        bool m_tmux{false};
        std::string m_exitDir;
        std::string m_cgroupBase;
        GFileMonitor* m_monitor{};
        std::map<std::string, CommandState> m_states;
        // Last cpu.stat usage per unit, for the rate.
        std::map<std::string, std::pair<uint64_t, gint64>> m_cpu;
        std::function<void(const std::string&)> m_changed;
    };
}
