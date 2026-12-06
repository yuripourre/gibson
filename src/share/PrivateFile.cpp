#include "PrivateFile.h"

#include <glib/gstdio.h>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <cstdio>

namespace Gibson
{
    bool WritePrivateFile(const std::string& path, std::string_view data)
    {
        const std::string temporary = path + ".tmp";
#ifdef _WIN32
        if (!g_file_set_contents(temporary.c_str(), data.data(), static_cast<gssize>(data.size()), nullptr))
        {
            return false;
        }
#else
        // A leftover from a crash is replaced, never reused: it could be someone else's file.
        unlink(temporary.c_str());
        const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0)
        {
            return false;
        }
        size_t done = 0;
        bool ok = true;
        while (done < data.size())
        {
            const ssize_t put = write(fd, data.data() + done, data.size() - done);
            if (put < 0 && errno == EINTR)
            {
                continue;
            }
            if (put <= 0)
            {
                ok = false;
                break;
            }
            done += static_cast<size_t>(put);
        }
        ok = ok && fsync(fd) == 0;
        ok = (close(fd) == 0) && ok;
        if (!ok)
        {
            unlink(temporary.c_str());
            return false;
        }
#endif
        if (g_rename(temporary.c_str(), path.c_str()) != 0)
        {
            g_unlink(temporary.c_str());
            return false;
        }
        return true;
    }

    std::string SecureRandomHex(size_t bytes)
    {
        std::string out;
#ifdef _WIN32
        for (size_t i = 0; i < bytes; ++i)
        {
            char hex[3];
            std::snprintf(hex, sizeof(hex), "%02x", static_cast<unsigned>(g_random_int_range(0, 256)));
            out += hex;
        }
        return out;
#else
        const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd < 0)
        {
            return {};
        }
        std::string raw(bytes, '\0');
        size_t got = 0;
        while (got < bytes)
        {
            const ssize_t n = read(fd, raw.data() + got, bytes - got);
            if (n < 0 && errno == EINTR)
            {
                continue;
            }
            if (n <= 0)
            {
                close(fd);
                return {};
            }
            got += static_cast<size_t>(n);
        }
        close(fd);
        for (const char c : raw)
        {
            char hex[3];
            std::snprintf(hex, sizeof(hex), "%02x", static_cast<unsigned>(static_cast<unsigned char>(c)));
            out += hex;
        }
        return out;
#endif
    }
}
