#include "Transport.h"

#include "TempDir.h"
#include "Wire.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <glib/gstdio.h>

#include <chrono>
#include <sys/stat.h>

#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <thread>

namespace Gibson
{
    namespace
    {
        // Sets an environment variable for one test, and puts it back.
        class EnvScope
        {
        public:
            EnvScope(const char* name, const char* value) : m_name(name)
            {
                const char* old = g_getenv(name);
                m_had = old != nullptr;
                m_old = old != nullptr ? old : "";
                if (value != nullptr)
                {
                    g_setenv(name, value, TRUE);
                }
                else
                {
                    g_unsetenv(name);
                }
            }
            ~EnvScope()
            {
                if (m_had)
                {
                    g_setenv(m_name, m_old.c_str(), TRUE);
                }
                else
                {
                    g_unsetenv(m_name);
                }
            }

        private:
            const char* m_name;
            bool m_had{};
            std::string m_old;
        };

        // Runs the shell line; returns its exit status and what it printed.
        int RunShell(const std::string& line, std::string& out, std::string& err)
        {
            gchar* standardOut = nullptr;
            gchar* standardError = nullptr;
            gint status = -1;
            const gchar* argv[] = {"/bin/sh", "-c", line.c_str(), nullptr};
            g_spawn_sync(nullptr, const_cast<gchar**>(argv), nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, &standardOut, &standardError, &status, nullptr);
            out = standardOut != nullptr ? standardOut : "";
            err = standardError != nullptr ? standardError : "";
            g_free(standardOut);
            g_free(standardError);
            return g_spawn_check_wait_status(status, nullptr) ? 0 : (WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        }
    }

    TEST(Transport, GibsonSshChoosesTheSshProgramAndItsOptions)
    {
        {
            EnvScope none("GIBSON_SSH", nullptr);
            EXPECT_EQ(SshCommand(), std::vector<std::string>({"ssh"}));
        }
        {
            EnvScope custom("GIBSON_SSH", "  ssh   -i /keys/vps  -o IdentitiesOnly=yes ");
            EXPECT_EQ(SshCommand(), (std::vector<std::string>{"ssh", "-i", "/keys/vps", "-o", "IdentitiesOnly=yes"}));
            // What Gibson adds comes after the user's words, and the address still follows "--".
            const std::vector<std::string> argv = SshArguments({"host.example", 22, ""});
            EXPECT_EQ(argv[1], "-i");
            EXPECT_EQ(argv[argv.size() - 3], "--");
            EXPECT_EQ(argv[argv.size() - 2], "host.example");
        }
        {
            EnvScope blank("GIBSON_SSH", "   ");
            EXPECT_EQ(SshCommand(), std::vector<std::string>({"ssh"}));
        }
    }

    TEST(Transport, WithoutAnAgentSshGetsTheKeyringsWhenThereIsOne)
    {
        g_autofree char* made = g_dir_make_tmp("gibson-agent-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        const std::string runtime = made;
        const std::string folder = runtime + "/gcr";
        const std::string socket = folder + "/ssh";
        EXPECT_EQ(SshAgentSocket(nullptr, runtime), "");
        ASSERT_EQ(g_mkdir(folder.c_str(), 0700), 0);
        ASSERT_TRUE(g_file_set_contents(socket.c_str(), "", 0, nullptr));
        EXPECT_EQ(SshAgentSocket(nullptr, runtime), socket);
        EXPECT_EQ(SshAgentSocket("", runtime), socket);
        // The user's own agent stays.
        EXPECT_EQ(SshAgentSocket("/run/own-agent", runtime), "");
        g_remove(socket.c_str());
        g_rmdir(folder.c_str());
        g_rmdir(runtime.c_str());
    }

    TEST(Transport, WithoutAnAccountSshChoosesTheLoginAndPortZeroMeans22)
    {
        EnvScope none("GIBSON_SSH", nullptr);
        const std::vector<std::string> argv = SshArguments({"10.0.0.2", 0, ""});
        EXPECT_EQ(std::find(argv.begin(), argv.end(), "-l"), argv.end());
        const auto port = std::find(argv.begin(), argv.end(), "-p");
        ASSERT_NE(port, argv.end());
        EXPECT_EQ(*(port + 1), "22");
        EXPECT_NE(std::find(argv.begin(), argv.end(), "-T"), argv.end());
    }

    TEST(Transport, TheConnectionCarriesTheBridgeAndNothingTheUsersSshConfigAdds)
    {
        EnvScope none("GIBSON_SSH", nullptr);
        const std::vector<std::string> argv = SshArguments({"10.0.0.2", 22, "me"});
        for (const char* wanted : {"-a", "-x", "ClearAllForwardings=yes", "ForwardAgent=no", "PermitLocalCommand=no", "ControlMaster=no", "BatchMode=yes"})
        {
            EXPECT_NE(std::find(argv.begin(), argv.end(), wanted), argv.end()) << wanted;
        }
        // Options end before the address, so nothing in it can be read as one.
        const auto dashes = std::find(argv.begin(), argv.end(), "--");
        ASSERT_NE(dashes, argv.end());
        EXPECT_EQ(*(dashes + 1), "10.0.0.2");
    }

    TEST(Transport, TheRemoteCommandFindsTheBridgeInTheUsersBinFolder)
    {
        const std::string command = RemoteBridgeCommand();
        EXPECT_NE(command.find("$HOME/.local/bin/gibson-attach"), std::string::npos);
        EXPECT_NE(command.find("exec \"$p\" --stdio"), std::string::npos);
    }

    TEST(Transport, SftpAsksForTheSubsystemNotTheBridge)
    {
        EnvScope none("GIBSON_SSH", nullptr);
        const std::vector<std::string> argv = SshSftpArguments({"10.0.0.2", 22, "me"});
        EXPECT_NE(std::find(argv.begin(), argv.end(), "-s"), argv.end());
        EXPECT_EQ(argv.back(), "sftp");
        EXPECT_EQ(std::find(argv.begin(), argv.end(), RemoteBridgeCommand()), argv.end());
        const auto dashes = std::find(argv.begin(), argv.end(), "--");
        ASSERT_NE(dashes, argv.end());
        EXPECT_EQ(*(dashes + 1), "10.0.0.2");
        EXPECT_EQ(*(dashes + 2), "sftp");
        for (const char* wanted : {"BatchMode=yes", "ClearAllForwardings=yes", "ControlMaster=no"})
        {
            EXPECT_NE(std::find(argv.begin(), argv.end(), wanted), argv.end()) << wanted;
        }
    }

    TEST(Transport, MoreOfSshsWordsAreMadeIntoSomethingToActOn)
    {
        const SshPeer target{"vps.example", 22, ""};
        EXPECT_NE(DescribeSshFailure("@@@ WARNING: REMOTE HOST IDENTIFICATION HAS CHANGED! @@@", target).find("ssh vps.example"), std::string::npos);
        EXPECT_NE(DescribeSshFailure("sh: gibson-attach: command not found", target).find("not installed"), std::string::npos);
        // Anything else: its last line, whole.
        EXPECT_EQ(DescribeSshFailure("first\nssh: Could not resolve hostname vps.example\n", target), "ssh: Could not resolve hostname vps.example");
    }

    TEST(Transport, ABrokenSshProgramIsReportedNotRun)
    {
        EnvScope broken("GIBSON_SSH", "/nonexistent/ssh-program");
        std::string error;
        EXPECT_EQ(SshTransport::Start({"127.0.0.1", 22, ""}, error), nullptr);
        EXPECT_NE(error.find("cannot run"), std::string::npos);
    }

    TEST(Transport, AnSshThatIgnoresTermIsKilledNotWaitedFor)
    {
        TestSupport::TempDir folder;
        const std::string program = folder / "stubborn-ssh";
        g_file_set_contents(program.c_str(), "#!/bin/sh\ntrap '' TERM\nwhile true; do sleep 1; done\n", -1, nullptr);
        chmod(program.c_str(), 0700);
        EnvScope stubborn("GIBSON_SSH", program.c_str());
        std::string error;
        auto ssh = SshTransport::Start({"127.0.0.1", 22, ""}, error);
        ASSERT_NE(ssh, nullptr) << error;
        // Let the shell set its trap before the signal comes.
        g_usleep(300 * 1000);
        const auto start = std::chrono::steady_clock::now();
        ssh->Shutdown();
        EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(6));
    }

    TEST(StdioBridge, TellsGibsonWhereTheLoginCameFromThenRelaysBothWays)
    {
        TestSupport::TempDir folder;
        const std::string path = folder / "share.sock";
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::strcpy(address.sun_path, path.c_str());
        const int listener = socket(AF_UNIX, SOCK_STREAM, 0);
        ASSERT_GE(listener, 0);
        ASSERT_EQ(bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
        ASSERT_EQ(listen(listener, 1), 0);

        std::string received;
        std::thread server([&] {
            const int client = accept(listener, nullptr, nullptr);
            char buffer[256];
            // The via frame, then "hello" from the other computer's end; its input ends there.
            while (true)
            {
                const ssize_t got = read(client, buffer, sizeof(buffer));
                if (got <= 0)
                {
                    break;
                }
                received.append(buffer, static_cast<size_t>(got));
            }
            const char reply[] = "world";
            EXPECT_EQ(write(client, reply, sizeof(reply) - 1), static_cast<ssize_t>(sizeof(reply) - 1));
            close(client);
        });
        std::string out, err;
        const std::string line = std::string("printf hello | SSH_CONNECTION='203.0.113.9 50000 10.0.0.1 22' ") + GIBSON_TEST_ATTACH + " --stdio '" + path + "'";
        EXPECT_EQ(RunShell(line, out, err), 0) << err;
        server.join();
        close(listener);

        EXPECT_EQ(out, "world");
        ASSERT_GE(received.size(), 4u);
        const std::string payload = received.substr(4, received.size() - 4 - 5);
        Fields via = ParseFields(payload);
        ASSERT_EQ(via.size(), 2u);
        EXPECT_EQ(via[0], "VIA");
        EXPECT_EQ(via[1], "203.0.113.9");
        EXPECT_EQ(received.substr(received.size() - 5), "hello");
        // The length in front is the frame's own.
        const size_t length = (static_cast<unsigned char>(received[0]) << 24) | (static_cast<unsigned char>(received[1]) << 16) |
                              (static_cast<unsigned char>(received[2]) << 8) | static_cast<unsigned char>(received[3]);
        EXPECT_EQ(length, payload.size());
    }

    TEST(StdioBridge, SaysSoWhenGibsonIsNotRunningForThisUser)
    {
        TestSupport::TempDir folder;
        std::string out, err;
        const std::string line = std::string(GIBSON_TEST_ATTACH) + " --stdio '" + (folder / "none.sock") + "' < /dev/null";
        EXPECT_NE(RunShell(line, out, err), 0);
        EXPECT_NE(err.find("Gibson is not running"), std::string::npos);
        EXPECT_TRUE(out.empty());
    }

    TEST(StdioBridge, FindsTheSocketThroughTheEnvironment)
    {
        TestSupport::TempDir folder;
        std::string out, err;
        const std::string line = "GIBSON_SHARE_SOCKET='" + (folder / "elsewhere.sock") + "' " + GIBSON_TEST_ATTACH + " --stdio < /dev/null";
        EXPECT_NE(RunShell(line, out, err), 0);
        EXPECT_NE(err.find("elsewhere.sock"), std::string::npos);
    }
}
