#pragma once

// The few calls Linux and macOS spell differently, under one name each, for
// the POSIX sources (Windows has WinPort.h). Header only: they are one line.

#ifndef _WIN32

#include <fcntl.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <util.h>
#else
#include <pty.h>
#endif

#include <cstddef>

namespace Gibson
{
    // An extended attribute on an open file, a path (not following a symlink at
    // the end for the path forms) or whether a path has one. macOS takes a
    // position and options where Linux takes flags, and keeps the name as given.
    inline int SetFileAttribute(int fd, const char* name, const void* value, size_t size)
    {
#ifdef __APPLE__
        return fsetxattr(fd, name, value, size, 0, 0);
#else
        return fsetxattr(fd, name, value, size, 0);
#endif
    }

    inline int SetPathAttribute(const char* path, const char* name, const void* value, size_t size)
    {
#ifdef __APPLE__
        return setxattr(path, name, value, size, 0, 0);
#else
        return setxattr(path, name, value, size, 0);
#endif
    }

    inline bool HasPathAttribute(const char* path, const char* name)
    {
#ifdef __APPLE__
        return getxattr(path, name, nullptr, 0, 0, 0) >= 0;
#else
        return getxattr(path, name, nullptr, 0) >= 0;
#endif
    }

    // rename that fails with EEXIST instead of replacing what is at `to`.
    inline int RenameNoReplace(int fromDir, const char* from, int toDir, const char* to)
    {
#ifdef __APPLE__
        return renameatx_np(fromDir, from, toDir, to, RENAME_EXCL);
#else
        return renameat2(fromDir, from, toDir, to, RENAME_NOREPLACE);
#endif
    }

#ifdef __APPLE__
    namespace PosixPortDetail
    {
        // macOS has no SOCK_CLOEXEC, pipe2 or accept4: the flag goes on after.
        // (A fork on another thread in between could inherit the descriptor;
        // Gibson's children close everything above stderr themselves.)
        inline int CloseOnExec(int fd)
        {
            if (fd >= 0)
            {
                fcntl(fd, F_SETFD, FD_CLOEXEC);
            }
            return fd;
        }
    }
#endif

    // socket(), accept() and pipe() with close-on-exec set.
    inline int SocketCloseOnExec(int domain, int type, int protocol)
    {
#ifdef __APPLE__
        return PosixPortDetail::CloseOnExec(socket(domain, type, protocol));
#else
        return socket(domain, type | SOCK_CLOEXEC, protocol);
#endif
    }

    inline int AcceptCloseOnExec(int listener)
    {
#ifdef __APPLE__
        return PosixPortDetail::CloseOnExec(accept(listener, nullptr, nullptr));
#else
        return accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
#endif
    }

    inline int PipeCloseOnExec(int fds[2])
    {
#ifdef __APPLE__
        if (pipe(fds) != 0)
        {
            return -1;
        }
        PosixPortDetail::CloseOnExec(fds[0]);
        PosixPortDetail::CloseOnExec(fds[1]);
        return 0;
#else
        return pipe2(fds, O_CLOEXEC);
#endif
    }

    // Closes every descriptor from `lowest` up, in a child between fork and exec
    // (async-signal-safe on both).
    inline void CloseFrom(int lowest)
    {
#ifdef __APPLE__
        const int top = getdtablesize();
        for (int fd = lowest; fd < top; ++fd)
        {
            close(fd);
        }
#else
        close_range(static_cast<unsigned>(lowest), ~0U, 0);
#endif
    }

    // execvp with its own environment (macOS has no execvpe), in a child after fork.
    inline int ExecWithEnvironment(const char* file, char* const argv[], char* const envp[])
    {
#ifdef __APPLE__
        *_NSGetEnviron() = const_cast<char**>(envp);
        return execvp(file, argv);
#else
        return execvpe(file, argv, envp);
#endif
    }

    // Whether the process at the other end of a unix socket runs as this user.
    inline bool PeerIsThisUser(int fd)
    {
#ifdef __APPLE__
        uid_t uid = 0;
        gid_t gid = 0;
        return getpeereid(fd, &uid, &gid) == 0 && uid == getuid();
#else
        ucred credentials{};
        socklen_t length = sizeof(credentials);
        return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) == 0 && credentials.uid == getuid();
#endif
    }
}

#endif
