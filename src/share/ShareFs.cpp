#include "ShareFs.h"

#include "Names.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include "PosixPort.h"
#include <unistd.h>

#include <glib.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr mode_t FolderMode = 0755;
        constexpr mode_t FileMode = 0644;
        constexpr int OpenDirFlags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
        constexpr int MaxRenameTries = 1000;

        std::vector<std::string> Split(const std::string& relative)
        {
            std::vector<std::string> parts;
            size_t start = 0;
            while (!relative.empty() && start <= relative.size())
            {
                const size_t slash = relative.find('/', start);
                parts.push_back(relative.substr(start, slash == std::string::npos ? std::string::npos : slash - start));
                if (slash == std::string::npos)
                {
                    break;
                }
                start = slash + 1;
            }
            return parts;
        }

        std::string Reason(int code)
        {
            return std::strerror(code);
        }

        bool Exists(int folder, const std::string& name)
        {
            struct stat info;
            return fstatat(folder, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0;
        }
    }

    ShareFs::~ShareFs()
    {
        if (m_root >= 0)
        {
            close(m_root);
        }
    }

    bool ShareFs::Open(const std::string& path)
    {
        if (m_root >= 0)
        {
            close(m_root);
            m_root = -1;
        }
        g_mkdir_with_parents(path.c_str(), FolderMode);
        m_root = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        m_path = path;
        return m_root >= 0;
    }

    int ShareFs::WalkFolder(int base, const std::string& relative, bool create, std::string& error) const
    {
        if (!ValidRelativePath(relative))
        {
            error = "bad path";
            return -1;
        }
        const std::vector<std::string> parts = Split(relative);
        if (static_cast<int>(parts.size()) > MaxFolderDepth)
        {
            error = "too deep";
            return -1;
        }
        // Not dup: that shares the read position, so a second listing would start at the end.
        int current = openat(base, ".", OpenDirFlags);
        if (current < 0)
        {
            error = Reason(errno);
            return -1;
        }
        for (const std::string& part : parts)
        {
            if (create)
            {
                mkdirat(current, part.c_str(), FolderMode);
            }
            const int next = openat(current, part.c_str(), OpenDirFlags);
            const int code = errno;
            close(current);
            if (next < 0)
            {
                error = Reason(code);
                return -1;
            }
            current = next;
        }
        return current;
    }

    bool ShareFs::List(const std::string& relative, int maxItems, std::vector<ShareItem>& items, std::string& error) const
    {
        if (m_root < 0)
        {
            error = "not shared";
            return false;
        }
        const int folder = WalkFolder(m_root, relative, false, error);
        if (folder < 0)
        {
            return false;
        }
        DIR* dir = fdopendir(folder);
        if (dir == nullptr)
        {
            close(folder);
            error = "cannot list";
            return false;
        }
        while (const dirent* entry = readdir(dir))
        {
            const std::string name = entry->d_name;
            if (!ValidFileName(name) || (relative.empty() && name == ReceivedFolder))
            {
                continue;
            }
            struct stat info;
            if (fstatat(dirfd(dir), name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0 || (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode)))
            {
                continue;
            }
            if (static_cast<int>(items.size()) >= maxItems)
            {
                break;
            }
            ShareItem item;
            item.name = name;
            item.directory = S_ISDIR(info.st_mode);
            item.size = item.directory ? 0 : static_cast<uint64_t>(info.st_size);
            item.mtime = static_cast<double>(info.st_mtime);
            items.push_back(std::move(item));
        }
        closedir(dir);
        return true;
    }

    int ShareFs::OpenRead(const std::string& relative, uint64_t& size, std::string& error) const
    {
        if (m_root < 0 || relative.empty() || !ValidRelativePath(relative))
        {
            error = "bad path";
            return -1;
        }
        const size_t slash = relative.rfind('/');
        const std::string folderPath = slash == std::string::npos ? std::string{} : relative.substr(0, slash);
        const std::string name = slash == std::string::npos ? relative : relative.substr(slash + 1);
        if (folderPath.empty() && name == ReceivedFolder)
        {
            error = "not shared";
            return -1;
        }
        if (folderPath.rfind(std::string(ReceivedFolder) + "/", 0) == 0 || folderPath == ReceivedFolder)
        {
            error = "not shared";
            return -1;
        }
        const int folder = WalkFolder(m_root, folderPath, false, error);
        if (folder < 0)
        {
            return -1;
        }
        // O_NONBLOCK so that a FIFO cannot hang us; regular files ignore it.
        const int file = openat(folder, name.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        const int code = errno;
        close(folder);
        if (file < 0)
        {
            error = Reason(code);
            return -1;
        }
        struct stat info;
        if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode))
        {
            close(file);
            error = "not a file";
            return -1;
        }
        size = static_cast<uint64_t>(info.st_size);
        return file;
    }

    std::string ShareFs::SafeFolderName(const std::string& name, const std::string& fingerprint)
    {
        std::string safe;
        for (const char c : SanitizeText(name, MaxPeerNameBytes))
        {
            safe += c == '/' ? '_' : c;
        }
        while (!safe.empty() && safe[0] == '.')
        {
            safe.erase(0, 1);
        }
        return ValidFileName(safe) && safe != "?" ? safe : "peer-" + fingerprint.substr(0, 8);
    }

    int ShareFs::ReceivedFolderFd(const std::string& sender, const std::string& folder, std::string& error) const
    {
        if (m_root < 0 || !ValidFileName(sender) || !ValidRelativePath(folder))
        {
            error = "bad path";
            return -1;
        }
        const std::string relative = std::string(ReceivedFolder) + "/" + sender + (folder.empty() ? "" : "/" + folder);
        return WalkFolder(m_root, relative, true, error);
    }

    bool ShareFs::MakeReceivedFolder(const std::string& sender, const std::string& folder, const std::string& name, std::string& error) const
    {
        if (!ValidFileName(name))
        {
            error = "bad name";
            return false;
        }
        const int parent = ReceivedFolderFd(sender, folder, error);
        if (parent < 0)
        {
            return false;
        }
        const bool ok = mkdirat(parent, name.c_str(), FolderMode) == 0 || errno == EEXIST;
        const int code = errno;
        close(parent);
        if (!ok)
        {
            error = Reason(code);
        }
        return ok;
    }

    bool ShareFs::BeginReceive(const std::string& sender, const std::string& folder, const std::string& name, uint64_t size,
        const std::string& fromFingerprint, Writer& writer, std::string& error) const
    {
        if (!ValidFileName(name))
        {
            error = "bad name";
            return false;
        }
        struct statvfs space;
        if (fstatvfs(m_root, &space) == 0)
        {
            const uint64_t available = static_cast<uint64_t>(space.f_bavail) * space.f_frsize;
            if (size > available || available - size < FreeSpaceReserve)
            {
                error = "not enough space";
                return false;
            }
        }
        const int parent = ReceivedFolderFd(sender, folder, error);
        if (parent < 0)
        {
            return false;
        }
        char partial[64];
        std::snprintf(partial, sizeof(partial), "%s%08x%08x", PartialPrefix, g_random_int(), g_random_int());
        const int file = openat(parent, partial, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, FileMode);
        if (file < 0)
        {
            error = Reason(errno);
            close(parent);
            return false;
        }
        fchmod(file, FileMode);
        // Best effort: file systems without user xattrs just do not record it.
        SetFileAttribute(file, FromAttribute, fromFingerprint.data(), fromFingerprint.size());
        writer.Abort();
        writer.m_folder = parent;
        writer.m_file = file;
        writer.m_partial = partial;
        writer.m_name = name;
        writer.m_expected = size;
        writer.m_written = 0;
        return true;
    }

    ShareFs::Writer::~Writer()
    {
        Abort();
    }

    bool ShareFs::Writer::Write(const char* data, size_t length)
    {
        if (m_file < 0 || m_written + length > m_expected)
        {
            return false;
        }
        while (length > 0)
        {
            const ssize_t done = write(m_file, data, length);
            if (done < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                return false;
            }
            data += done;
            length -= static_cast<size_t>(done);
            m_written += static_cast<uint64_t>(done);
        }
        return true;
    }

    bool ShareFs::Writer::Commit(std::string& finalName)
    {
        if (m_file < 0 || m_written != m_expected)
        {
            Abort();
            return false;
        }
        fsync(m_file);
        close(m_file);
        m_file = -1;
        for (int tries = 0; tries < MaxRenameTries; ++tries)
        {
            const std::string candidate = UniqueName(m_name, [&](const std::string& n) { return Exists(m_folder, n); });
            if (RenameNoReplace(m_folder, m_partial.c_str(), m_folder, candidate.c_str()) == 0)
            {
                finalName = candidate;
                close(m_folder);
                m_folder = -1;
                m_partial.clear();
                return true;
            }
            if (errno != EEXIST)
            {
                break;
            }
        }
        Abort();
        return false;
    }

    void ShareFs::Writer::Abort()
    {
        if (m_file >= 0)
        {
            close(m_file);
            m_file = -1;
        }
        if (m_folder >= 0)
        {
            if (!m_partial.empty())
            {
                unlinkat(m_folder, m_partial.c_str(), 0);
            }
            close(m_folder);
            m_folder = -1;
        }
        m_partial.clear();
    }

    void ShareFs::SweepFolder(int folder, int depth) const
    {
        DIR* dir = fdopendir(folder);
        if (dir == nullptr)
        {
            close(folder);
            return;
        }
        while (const dirent* entry = readdir(dir))
        {
            const std::string name = entry->d_name;
            if (name == "." || name == "..")
            {
                continue;
            }
            if (name.rfind(PartialPrefix, 0) == 0)
            {
                unlinkat(dirfd(dir), name.c_str(), 0);
            }
            else if (depth < MaxFolderDepth)
            {
                const int child = openat(dirfd(dir), name.c_str(), OpenDirFlags);
                if (child >= 0)
                {
                    SweepFolder(child, depth + 1);
                }
            }
        }
        closedir(dir);
    }

    void ShareFs::SweepPartials() const
    {
        if (m_root < 0)
        {
            return;
        }
        std::string error;
        const int received = WalkFolder(m_root, ReceivedFolder, false, error);
        if (received >= 0)
        {
            SweepFolder(received, 0);
        }
    }
}
