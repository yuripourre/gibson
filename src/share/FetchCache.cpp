#include "FetchCache.h"

#include "Names.h"
#include "Peer.h"
#include "ShareFs.h"
#include "Wire.h"

#include <fcntl.h>
#ifdef _WIN32
#include "WinPort.h"
#else
#include <ftw.h>
#include <sys/statvfs.h>
#include "PosixPort.h"
#include <unistd.h>
#endif

#include <glib.h>
#include <glib/gstdio.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr int FolderDepthForRemoval = 16;
        constexpr int FolderMode = 0700;
        constexpr int FileMode = 0600;

        int RemoveEntry(const char* path, const struct stat*, int, struct FTW* info)
        {
            // The folder itself stays.
            if (info->level > 0)
            {
                remove(path);
            }
            return 0;
        }
    }

    void FetchCache::Reset() const
    {
        g_mkdir_with_parents(m_folder.c_str(), FolderMode);
        nftw(m_folder.c_str(), RemoveEntry, FolderDepthForRemoval, FTW_DEPTH | FTW_PHYS);
    }

    bool FetchCache::HasRoomFor(uint64_t size) const
    {
        if (size > MaxCacheBytes || m_bytes + size > MaxCacheBytes)
        {
            return false;
        }
        struct statvfs space;
        if (statvfs(m_folder.c_str(), &space) != 0)
        {
            return true;
        }
        const uint64_t free = static_cast<uint64_t>(space.f_bavail) * space.f_frsize;
        return size <= free && free - size >= FreeSpaceReserve;
    }

    bool FetchCache::Store(Channel& channel, const std::string& fingerprint, const std::string& relative, uint64_t size, std::string& pathOrError)
    {
        if (!HasRoomFor(size))
        {
            pathOrError = "Not enough room to download that here.";
            return false;
        }
        const size_t slash = relative.rfind('/');
        const std::string name = relative.substr(slash == std::string::npos ? 0 : slash + 1);
        if (!ValidFileName(name))
        {
            pathOrError = "That name cannot be saved here.";
            return false;
        }
        char token[32];
        std::snprintf(token, sizeof(token), "%08x%08x", g_random_int(), g_random_int());
        const std::string folder = m_folder + "/" + ShortFingerprint(fingerprint) + "-" + token;
        g_mkdir_with_parents(folder.c_str(), FolderMode);
        const std::string path = folder + "/" + name;
        const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, FileMode);
        if (fd < 0)
        {
            pathOrError = "Cannot write the download.";
            return false;
        }
#ifndef _WIN32
        // From that computer, wherever it is copied to: never launched as a program.
        SetFileAttribute(fd, FromAttribute, fingerprint.data(), fingerprint.size());
#endif
        std::vector<char> buffer(ChunkBytes);
        uint64_t left = size;
        bool ok = true;
        while (ok && left > 0)
        {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
            ok = channel.ReadExactly(buffer.data(), want) && write(fd, buffer.data(), want) == static_cast<ssize_t>(want);
            left -= want;
        }
        close(fd);
        if (!ok)
        {
            unlink(path.c_str());
            pathOrError = "The download was cut short.";
            return false;
        }
#ifdef _WIN32
        // The same mark in an NTFS stream (as received files carry): never launched
        // as a program; where the stream cannot be written the file is not kept.
        const HANDLE stream =
            CreateFileW((Widen(path) + L":gibson.from").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written = 0;
        const bool marked = stream != INVALID_HANDLE_VALUE &&
                            WriteFile(stream, fingerprint.data(), static_cast<DWORD>(fingerprint.size()), &written, nullptr) &&
                            written == fingerprint.size();
        if (stream != INVALID_HANDLE_VALUE)
        {
            CloseHandle(stream);
        }
        if (!marked)
        {
            unlink(path.c_str());
            pathOrError = "Cannot mark the download as from another computer.";
            return false;
        }
#endif
        m_bytes += size;
        pathOrError = path;
        return true;
    }
}
