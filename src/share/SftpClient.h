#pragma once

// List and read a remote filesystem over OpenSSH's SFTP subsystem (a short-lived
// ssh -s sftp child). Paths are absolute; ".." is refused. Used by the browser
// terminals page to show a paired computer's files.

#include "Transport.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // Same order as share listings.
    constexpr int MaxSftpListItems = 2000;
    // A single download may be this large; larger files are refused.
    constexpr uint64_t MaxSftpDownloadBytes = 256ull * 1024 * 1024;

    struct SftpEntry
    {
        std::string name;
        bool directory{};
        uint64_t size{};
        // Seconds since the epoch; 0 when the server did not say.
        double mtime{};
    };

    // Absolute path with no ".." or "." segments and no NULs. Empty path becomes "/".
    // False with `error` when the path is refused.
    bool NormalizeSftpPath(std::string_view path, std::string& out, std::string& error);

    // Lists `path` on `target` over SFTP. False with `error` on failure.
    bool SftpList(const SshPeer& target, const std::string& path, std::vector<SftpEntry>& entries, std::string& error);
    // Reads a regular file into `bytes` (at most MaxSftpDownloadBytes). False with `error`.
    bool SftpRead(const SshPeer& target, const std::string& path, std::string& bytes, std::string& error);
}
