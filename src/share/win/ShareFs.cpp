// The shared folder on Windows. Paths are walked one name at a time and a
// reparse point (a link, or a junction) is refused, so nothing outside the
// folder is reachable. The sender mark is an NTFS stream, ":gibson.from".

#include "ShareFs.h"

#include "Names.h"
#include "WinPort.h"

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

#include <glib.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr int FolderMode = 0755;
        constexpr int FileMode = 0644;
        constexpr int MaxRenameTries = 1000;
        constexpr wchar_t const* SenderStream = L":gibson.from";

        std::mutex g_dirsMutex;
        std::map<int, std::string> g_dirs;

        std::string Join(const std::string& dir, const std::string& name)
        {
            if (dir.empty())
            {
                return name;
            }
            if (dir.back() == '/' || dir.back() == '\\')
            {
                return dir + name;
            }
            return dir + "/" + name;
        }

        // `path` with every part's long name: NTFS also answers to 8.3 short names,
        // RECEIV~1 for Received. Empty when it cannot be found.
        std::wstring LongPath(const std::string& path)
        {
            const std::wstring wide = Widen(path);
            const DWORD needed = GetLongPathNameW(wide.c_str(), nullptr, 0);
            if (needed == 0)
            {
                return {};
            }
            std::wstring out(needed, L'\0');
            const DWORD got = GetLongPathNameW(wide.c_str(), out.data(), needed);
            if (got == 0 || got >= needed)
            {
                return {};
            }
            out.resize(got);
            for (wchar_t& c : out)
            {
                c = c == L'/' ? L'\\' : static_cast<wchar_t>(towlower(c));
            }
            return out;
        }

        // Whether `path` is in (or is) the shared folder `root`'s Received folder,
        // whatever name reached it.
        bool UnderReceived(const std::string& root, const std::string& path)
        {
            const std::wstring longRoot = LongPath(root);
            const std::wstring longPath = LongPath(path);
            if (longRoot.empty() || longPath.empty())
            {
                // Not there (opening it fails next), or the root is gone.
                return false;
            }
            std::wstring received = longRoot;
            if (received.back() != L'\\')
            {
                received += L'\\';
            }
            for (const char c : std::string(ReceivedFolder))
            {
                received += static_cast<wchar_t>(towlower(static_cast<unsigned char>(c)));
            }
            return longPath == received || longPath.compare(0, received.size() + 1, received + L'\\') == 0;
        }

        bool Reparse(const std::string& path)
        {
            const DWORD attributes = GetFileAttributesW(Widen(path).c_str());
            return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        }

        int OpenDir(const std::string& path)
        {
            if (Reparse(path))
            {
                return -1;
            }
            const HANDLE handle = CreateFileW(Widen(path).c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (handle == INVALID_HANDLE_VALUE)
            {
                return -1;
            }
            const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(handle), 0);
            if (fd < 0)
            {
                CloseHandle(handle);
                return -1;
            }
            std::lock_guard lock(g_dirsMutex);
            g_dirs[fd] = path;
            return fd;
        }

        void CloseDir(int fd)
        {
            if (fd < 0)
            {
                return;
            }
            {
                std::lock_guard lock(g_dirsMutex);
                g_dirs.erase(fd);
            }
            _close(fd);
        }

        std::string DirPath(int fd)
        {
            std::lock_guard lock(g_dirsMutex);
            const auto found = g_dirs.find(fd);
            return found == g_dirs.end() ? std::string{} : found->second;
        }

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

        bool WriteStream(const std::string& path, const std::string& text)
        {
            const HANDLE file = CreateFileW((Widen(path) + SenderStream).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                return false;
            }
            DWORD wrote = 0;
            const BOOL ok = text.empty() || WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr);
            CloseHandle(file);
            return ok != FALSE;
        }
    }

    ShareFs::~ShareFs()
    {
        CloseDir(m_root);
        m_root = -1;
    }

    bool ShareFs::Open(const std::string& path)
    {
        if (m_root >= 0)
        {
            CloseDir(m_root);
            m_root = -1;
        }
        g_mkdir_with_parents(path.c_str(), FolderMode);
        m_root = OpenDir(path);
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
        std::string current = DirPath(base);
        if (current.empty())
        {
            error = "not shared";
            return -1;
        }
        for (const std::string& part : parts)
        {
            const std::string next = Join(current, part);
            if (Reparse(next))
            {
                error = "link";
                return -1;
            }
            if (create)
            {
                g_mkdir_with_parents(next.c_str(), FolderMode);
            }
            current = next;
        }
        const int fd = OpenDir(current);
        if (fd < 0)
        {
            error = std::strerror(errno);
            return -1;
        }
        return fd;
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
        const std::string path = DirPath(folder);
        const std::wstring pattern = Widen(Join(path, "*"));
        WIN32_FIND_DATAW found{};
        const HANDLE listing = FindFirstFileW(pattern.c_str(), &found);
        if (listing == INVALID_HANDLE_VALUE)
        {
            CloseDir(folder);
            error = "cannot list";
            return false;
        }
        do
        {
            const std::string name = Narrow(found.cFileName);
            if (!ValidFileName(name) || (relative.empty() && g_ascii_strcasecmp(name.c_str(), ReceivedFolder) == 0))
            {
                continue;
            }
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            {
                continue;
            }
            const bool directory = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (static_cast<int>(items.size()) >= maxItems)
            {
                break;
            }
            ShareItem item;
            item.name = name;
            item.directory = directory;
            item.size = directory ? 0 : (static_cast<uint64_t>(found.nFileSizeHigh) << 32) | found.nFileSizeLow;
            item.mtime = 0;
            items.push_back(std::move(item));
        } while (FindNextFileW(listing, &found));
        FindClose(listing);
        CloseDir(folder);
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
        // NTFS does not tell received/ from Received/.
        const auto received = [](const std::string& text) {
            return g_ascii_strncasecmp(text.c_str(), ReceivedFolder, std::strlen(ReceivedFolder)) == 0 &&
                (text.size() == std::strlen(ReceivedFolder) || text[std::strlen(ReceivedFolder)] == '/');
        };
        if (folderPath.empty() && g_ascii_strcasecmp(name.c_str(), ReceivedFolder) == 0)
        {
            error = "not shared";
            return -1;
        }
        if (received(folderPath))
        {
            error = "not shared";
            return -1;
        }
        const int folder = WalkFolder(m_root, folderPath, false, error);
        if (folder < 0)
        {
            return -1;
        }
        const std::string path = Join(DirPath(folder), name);
        CloseDir(folder);
        if (Reparse(path))
        {
            error = "link";
            return -1;
        }
        // RECEIV~1/<computer>/file is Received/<computer>/file: not shared either.
        if (UnderReceived(DirPath(m_root), path))
        {
            error = "not shared";
            return -1;
        }
        const int file = _wopen(Widen(path).c_str(), _O_RDONLY | _O_BINARY);
        if (file < 0)
        {
            error = std::strerror(errno);
            return -1;
        }
        LARGE_INTEGER length{};
        if (!GetFileSizeEx(reinterpret_cast<HANDLE>(_get_osfhandle(file)), &length))
        {
            _close(file);
            error = "not a file";
            return -1;
        }
        size = static_cast<uint64_t>(length.QuadPart);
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
        const std::string path = Join(DirPath(parent), name);
        CloseDir(parent);
        if (Reparse(path))
        {
            error = "link";
            return false;
        }
        if (g_mkdir_with_parents(path.c_str(), FolderMode) != 0 && !g_file_test(path.c_str(), G_FILE_TEST_IS_DIR))
        {
            error = std::strerror(errno);
            return false;
        }
        return true;
    }

    bool ShareFs::BeginReceive(const std::string& sender, const std::string& folder, const std::string& name, uint64_t size,
        const std::string& fromFingerprint, Writer& writer, std::string& error) const
    {
        if (!ValidFileName(name))
        {
            error = "bad name";
            return false;
        }
        ULARGE_INTEGER available{};
        if (GetDiskFreeSpaceExW(Widen(m_path).c_str(), &available, nullptr, nullptr))
        {
            if (size > available.QuadPart || available.QuadPart - size < FreeSpaceReserve)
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
        const std::string path = Join(DirPath(parent), partial);
        const int file = _wopen(Widen(path).c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, FileMode);
        if (file < 0)
        {
            error = std::strerror(errno);
            CloseDir(parent);
            return false;
        }
        WriteStream(path, fromFingerprint);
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
            const int done = _write(m_file, data, static_cast<unsigned>(length));
            if (done < 0)
            {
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
        const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(m_file));
        if (handle != INVALID_HANDLE_VALUE)
        {
            FlushFileBuffers(handle);
        }
        _close(m_file);
        m_file = -1;
        const std::string folder = DirPath(m_folder);
        const std::string partial = Join(folder, m_partial);
        for (int tries = 0; tries < MaxRenameTries; ++tries)
        {
            const std::string candidate = UniqueName(m_name, [&](const std::string& taken) { return GetFileAttributesW(Widen(Join(folder, taken)).c_str()) != INVALID_FILE_ATTRIBUTES; });
            if (MoveFileExW(Widen(partial).c_str(), Widen(Join(folder, candidate)).c_str(), MOVEFILE_WRITE_THROUGH))
            {
                finalName = candidate;
                CloseDir(m_folder);
                m_folder = -1;
                m_partial.clear();
                return true;
            }
            if (GetLastError() != ERROR_ALREADY_EXISTS)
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
            _close(m_file);
            m_file = -1;
        }
        if (m_folder >= 0)
        {
            if (!m_partial.empty())
            {
                DeleteFileW(Widen(Join(DirPath(m_folder), m_partial)).c_str());
            }
            CloseDir(m_folder);
            m_folder = -1;
        }
        m_partial.clear();
    }

    void ShareFs::SweepFolder(int folder, int depth) const
    {
        const std::string path = DirPath(folder);
        if (path.empty())
        {
            CloseDir(folder);
            return;
        }
        WIN32_FIND_DATAW found{};
        const HANDLE listing = FindFirstFileW(Widen(Join(path, "*")).c_str(), &found);
        if (listing == INVALID_HANDLE_VALUE)
        {
            CloseDir(folder);
            return;
        }
        do
        {
            const std::string name = Narrow(found.cFileName);
            if (name == "." || name == ".." || (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            {
                continue;
            }
            if (name.rfind(PartialPrefix, 0) == 0)
            {
                DeleteFileW(Widen(Join(path, name)).c_str());
            }
            else if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && depth < MaxFolderDepth)
            {
                const int child = OpenDir(Join(path, name));
                if (child >= 0)
                {
                    SweepFolder(child, depth + 1);
                }
            }
        } while (FindNextFileW(listing, &found));
        FindClose(listing);
        CloseDir(folder);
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
