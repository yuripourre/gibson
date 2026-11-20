#pragma once

// A command in a pty of its own (POSIX only): what a browser terminal talks to.

#ifndef _WIN32

#include <sys/types.h>

#include <string>
#include <vector>

namespace Gibson
{
    class Pty
    {
    public:
        Pty() = default;
        ~Pty();
        Pty(const Pty&) = delete;
        Pty& operator=(const Pty&) = delete;

        // Runs `args` (TERM=xterm-256color) in a new session of `cols` x `rows`.
        bool Start(const std::vector<std::string>& args, int cols, int rows);
        int Master() const { return m_master; }
        void Resize(int cols, int rows) const;
        // Writes it all, waiting briefly when the pty is full; false on failure.
        bool Write(const std::string& data) const;
        // Reads what is there: >0 bytes, 0 for nothing now, -1 when the other end is gone.
        long Read(char* buffer, size_t size) const;
        // True once the command has ended.
        bool Reap();
        // Hangs the session up, killing it when it does not go.
        void Stop();

    private:
        int m_master{-1};
        pid_t m_pid{};
        bool m_reaped{};
    };
}

#endif
