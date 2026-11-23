#include "Untrusted.h"

#include "Peer.h"

#include <gio/gio.h>
#include <glib.h>
#ifndef _WIN32
#include <sys/xattr.h>
#else
#include "WinPort.h"
#endif

namespace Gibson
{
    bool UnderFolder(const std::string& path, const std::string& folder)
    {
        std::string a = path;
        std::string b = folder + "/";
#ifdef _WIN32
        // Either slash, and any case: C:\Users\me\AppData\Local\gibson\share\x
        // is under ...\Local\gibson/share, the way g_build_filename writes it.
        for (std::string* text : {&a, &b})
        {
            for (char& c : *text)
            {
                c = c == '\\' ? '/' : g_ascii_tolower(c);
            }
        }
#endif
        return a.compare(0, b.size(), b) == 0;
    }

    bool FromAnotherComputer(const std::string& path)
    {
        if (path.empty())
        {
            return false;
        }
#ifdef _WIN32
        const HANDLE stream = CreateFileW((Widen(path) + L":gibson.from").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (stream != INVALID_HANDLE_VALUE)
        {
            CloseHandle(stream);
            return true;
        }
#else
        if (getxattr(path.c_str(), FromAttribute, nullptr, 0) >= 0)
        {
            return true;
        }
#endif
        g_autofree char* fetched = g_build_filename(g_get_user_cache_dir(), FetchedFolder, nullptr);
        if (UnderFolder(path, fetched))
        {
            return true;
        }
        if (path.find(std::string("/") + ReceivedFolder + "/") != std::string::npos)
        {
            return true;
        }
        return path.find(std::string("\\") + ReceivedFolder + "\\") != std::string::npos;
    }

    bool MarkFromAnotherComputer(const std::string& path, const std::string& fingerprint)
    {
        if (path.empty())
        {
            return false;
        }
#ifdef _WIN32
        const HANDLE stream = CreateFileW((Widen(path) + L":gibson.from").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (stream == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        DWORD written = 0;
        const bool ok = WriteFile(stream, fingerprint.data(), static_cast<DWORD>(fingerprint.size()), &written, nullptr) && written == fingerprint.size();
        CloseHandle(stream);
        return ok;
#else
        return setxattr(path.c_str(), FromAttribute, fingerprint.data(), fingerprint.size(), 0) == 0;
#endif
    }

    ForeignKind KindOfForeignFile(const std::string& path)
    {
        g_autofree char* lower = g_ascii_strdown(path.c_str(), -1);
        if (g_str_has_suffix(lower, ".desktop"))
        {
            return ForeignKind::Text;
        }
        // By name, as Windows and some handlers go by it whatever is inside.
        static const char* const programs[] = {".exe", ".com", ".scr", ".msi", ".msix", ".appx", ".dll", ".lnk", ".url", ".hta", ".cpl", ".jar",
            ".jnlp", ".appimage", ".flatpak", ".flatpakref", ".flatpakrepo", ".rpm", ".deb", ".snap", ".run", ".bin", ".apk", ".pif", ".reg",
            ".application", ".scf", ".iso", ".img", ".vhd", ".vhdx"};
        for (const char* suffix : programs)
        {
            if (g_str_has_suffix(lower, suffix))
            {
                return ForeignKind::Program;
            }
        }
        static const char* const scripts[] = {".sh", ".bash", ".zsh", ".fish", ".csh", ".ksh", ".bat", ".cmd", ".ps1", ".psm1", ".vbs", ".vbe",
            ".js", ".jse", ".wsf", ".wsh", ".py", ".pyw", ".pl", ".rb", ".php", ".command", ".tool"};
        for (const char* suffix : scripts)
        {
            if (g_str_has_suffix(lower, suffix))
            {
                return ForeignKind::Text;
            }
        }
        // And by what is inside, for one whose name says nothing.
        g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
        g_autoptr(GFileInfo) info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE, G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
        const char* type = info ? g_file_info_get_content_type(info) : nullptr;
        if (type == nullptr)
        {
            return ForeignKind::Plain;
        }
        g_autofree char* mime = g_content_type_get_mime_type(type);
        const char* kind = mime ? mime : type;
        static const char* const programTypes[] = {"application/x-executable", "application/x-pie-executable", "application/x-sharedlib",
            "application/x-ms-dos-executable", "application/x-msdownload", "application/vnd.microsoft.portable-executable", "application/x-msi",
            "application/x-ms-shortcut", "application/java-archive", "application/x-java-archive", "application/x-java-jnlp-file",
            "application/x-appimage", "application/vnd.appimage", "application/x-iso9660-appimage", "application/vnd.flatpak",
            "application/vnd.flatpak.ref", "application/vnd.flatpak.repo", "application/x-rpm", "application/vnd.debian.binary-package",
            "application/x-deb", "application/vnd.android.package-archive", "application/x-mach-binary"};
        for (const char* program : programTypes)
        {
            g_autofree char* other = g_content_type_from_mime_type(program);
            if (g_strcmp0(kind, program) == 0 || (other && g_content_type_is_a(type, other)))
            {
                return ForeignKind::Program;
            }
        }
        static const char* const textTypes[] = {"application/x-desktop", "application/x-shellscript", "application/x-perl", "text/x-python",
            "text/x-python3", "application/x-ruby", "application/x-php", "application/x-csh", "application/javascript", "text/javascript"};
        for (const char* text : textTypes)
        {
            g_autofree char* other = g_content_type_from_mime_type(text);
            if (g_strcmp0(kind, text) == 0 || (other && g_content_type_is_a(type, other)))
            {
                return ForeignKind::Text;
            }
        }
        return ForeignKind::Plain;
    }
}
