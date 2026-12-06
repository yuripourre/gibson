#pragma once

// What the tests that put two Gibsons side by side in one process share: a stand-in for
// ssh (tests/support/fake-ssh.sh) that runs `gibson-attach --stdio` against the socket of the
// Gibson the "port" names. A machine in a test takes a port of its own (which is never opened:
// it only picks a socket), and listens on its socket.

#include <glib.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

namespace Gibson::TestSupport
{
    // The folder every machine's socket is in, made once for the run.
    inline const std::string& SocketFolder()
    {
        static const std::string folder = [] {
            g_autofree char* path = g_dir_make_tmp("gibson-ssh-XXXXXX", nullptr);
            std::string made = path != nullptr ? path : "/tmp";
            // Only the folder this run made: it holds nothing but sockets, and is not left behind.
            if (path != nullptr)
            {
                static const std::string toRemove = made;
                std::atexit([] {
                    std::error_code ignored;
                    std::filesystem::remove_all(toRemove, ignored);
                });
            }
            return made;
        }();
        return folder;
    }

    // Points GIBSON_SSH at the stand-in, once.
    inline void InstallFakeSsh()
    {
        static const bool once = [] {
            g_setenv("GIBSON_SSH", GIBSON_TEST_SSH, TRUE);
            g_setenv("GIBSON_TEST_ATTACH", GIBSON_TEST_ATTACH, TRUE);
            g_setenv("GIBSON_TEST_SOCKETS", SocketFolder().c_str(), TRUE);
            return true;
        }();
        (void) once;
    }

    // A port no other machine of this run has (and not likely any real one).
    inline uint16_t NextSshPort()
    {
        static std::atomic<int> next{static_cast<int>(20000 + g_random_int_range(0, 20000))};
        return static_cast<uint16_t>(next++);
    }

    inline std::string SocketFor(uint16_t port)
    {
        return SocketFolder() + "/" + std::to_string(port) + ".sock";
    }
}
