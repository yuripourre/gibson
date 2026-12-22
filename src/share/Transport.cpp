#include "Transport.h"

#include "LocalApi.h"

#include <glib.h>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <mutex>
#include <sstream>

namespace Gibson
{
    namespace
    {
        constexpr int ConnectTimeoutSeconds = 8;
        constexpr int AliveIntervalSeconds = 10;
        constexpr int AliveCount = 3;
        constexpr size_t MaxDiagnosticBytes = 2048;
        constexpr const char* DefaultSsh = "ssh";

        class Local : public Transport
        {
        public:
            explicit Local(int fd)
                : m_fd{fd}
            {
            }
            ~Local() override { CloseLocal(m_fd); }

            long Read(char* buffer, size_t length) override { return ReadLocal(m_fd, buffer, length); }
            bool Write(const char* data, size_t length) override { return SendAllFd(m_fd, std::string_view(data, length)); }
            void Shutdown() override { ShutdownLocal(m_fd); }

        private:
            int m_fd;
        };

        long ReadFd(int fd, char* buffer, size_t length)
        {
#ifdef _WIN32
            return _read(fd, buffer, static_cast<unsigned>(length));
#else
            for (;;)
            {
                const ssize_t got = read(fd, buffer, length);
                if (got < 0 && errno == EINTR)
                {
                    continue;
                }
                return static_cast<long>(got);
            }
#endif
        }

        bool WriteFd(int fd, const char* data, size_t length)
        {
            while (length > 0)
            {
#ifdef _WIN32
                const int put = _write(fd, data, static_cast<unsigned>(length));
#else
                const ssize_t put = write(fd, data, length);
                if (put < 0 && errno == EINTR)
                {
                    continue;
                }
#endif
                if (put <= 0)
                {
                    return false;
                }
                data += put;
                length -= static_cast<size_t>(put);
            }
            return true;
        }

        void CloseFd(int& fd)
        {
            if (fd >= 0)
            {
#ifdef _WIN32
                _close(fd);
#else
                close(fd);
#endif
                fd = -1;
            }
        }

        // How long ssh has to end after a TERM before it is killed.
        constexpr int TermGraceMs = 2000;

        class Ssh : public SshTransport
        {
        public:
            Ssh(GPid pid, int in, int out, int err)
                : m_pid{pid}
                , m_in{in}
                , m_out{out}
                , m_err{err}
            {
            }
            ~Ssh() override
            {
                Stop();
                CloseFd(m_in);
                CloseFd(m_out);
                CloseFd(m_err);
                g_spawn_close_pid(m_pid);
            }

            long Read(char* buffer, size_t length) override { return ReadFd(m_out, buffer, length); }
            bool Write(const char* data, size_t length) override { return WriteFd(m_in, data, length); }
            void Shutdown() override { Stop(); }

            std::string Diagnose() override
            {
                Stop();
                std::string said;
                char buffer[512];
                while (said.size() < MaxDiagnosticBytes)
                {
                    const long got = ReadFd(m_err, buffer, sizeof(buffer));
                    if (got <= 0)
                    {
                        break;
                    }
                    said.append(buffer, static_cast<size_t>(got));
                }
                return said;
            }

        private:
            // ssh ends when told to, which closes the pipes and wakes whoever reads them.
            void Stop()
            {
                std::lock_guard lock(m_mutex);
                if (m_stopped)
                {
                    return;
                }
                m_stopped = true;
#ifdef _WIN32
                TerminateProcess(m_pid, 1);
#else
                // Reaped here, so none is left behind. ssh ends on a TERM; one that does not (stuck in
                // a system call, or its own handler) gets a KILL after a moment, so this never hangs.
                kill(m_pid, SIGTERM);
                int status = 0;
                for (int waited = 0; waited < TermGraceMs; waited += 20)
                {
                    pid_t done;
                    while ((done = waitpid(m_pid, &status, WNOHANG)) < 0 && errno == EINTR)
                    {
                    }
                    if (done != 0)
                    {
                        return;
                    }
                    g_usleep(20 * 1000);
                }
                kill(m_pid, SIGKILL);
                while (waitpid(m_pid, &status, 0) < 0 && errno == EINTR)
                {
                }
#endif
            }

            GPid m_pid;
            int m_in;
            int m_out;
            int m_err;
            std::mutex m_mutex;
            bool m_stopped{};
        };

        std::string Trimmed(std::string text)
        {
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
            {
                text.pop_back();
            }
            return text;
        }

        std::vector<std::string> SshBaseArguments(const SshPeer& target)
        {
            std::vector<std::string> argv = SshCommand();
            // Keys only (a login that needs a password has nobody to ask), and the host keys
            // ssh already knows: nothing here makes a computer trusted that ssh would not.
            for (const std::string& option :
                {std::string("-T"), std::string("-a"), std::string("-x"), std::string("-o"), std::string("BatchMode=yes"), std::string("-o"),
                    // This connection carries Gibson's bridge and nothing else: whatever the user's ssh config
                    // says about forwards, an agent, a command to run locally or a shared connection stays off it.
                    std::string("ClearAllForwardings=yes"), std::string("-o"), std::string("ForwardAgent=no"), std::string("-o"),
                    std::string("PermitLocalCommand=no"), std::string("-o"), std::string("ControlMaster=no"), std::string("-o"),
                    std::string("ControlPath=none"), std::string("-o"),
                    "ConnectTimeout=" + std::to_string(ConnectTimeoutSeconds), std::string("-o"),
                    "ServerAliveInterval=" + std::to_string(AliveIntervalSeconds), std::string("-o"),
                    "ServerAliveCountMax=" + std::to_string(AliveCount), std::string("-o"), std::string("LogLevel=ERROR"), std::string("-p"),
                    std::to_string(target.port == 0 ? 22 : target.port)})
            {
                argv.push_back(option);
            }
            if (!target.user.empty())
            {
                argv.push_back("-l");
                argv.push_back(target.user);
            }
            return argv;
        }

        std::unique_ptr<SshTransport> StartArgv(const std::vector<std::string>& argv, std::string& error)
        {
#ifndef _WIN32
            // Writing to ssh after it ended must fail, not end this program.
            static std::once_flag once;
            std::call_once(once, [] { signal(SIGPIPE, SIG_IGN); });
#endif
            std::vector<char*> raw;
            for (const std::string& word : argv)
            {
                raw.push_back(const_cast<char*>(word.c_str()));
            }
            raw.push_back(nullptr);
            GPid pid{};
            gint in = -1, out = -1, err = -1;
            g_autoptr(GError) failure = nullptr;
            // Looked up each time: the agent may have come up since this program started.
            g_auto(GStrv) environment = g_get_environ();
            const std::string agent = SshAgentSocket(g_environ_getenv(environment, "SSH_AUTH_SOCK"), g_get_user_runtime_dir());
            if (!agent.empty())
            {
                environment = g_environ_setenv(environment, "SSH_AUTH_SOCK", agent.c_str(), TRUE);
            }
            if (!g_spawn_async_with_pipes(nullptr, raw.data(), environment,
                    static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_CLOEXEC_PIPES), nullptr, nullptr, &pid, &in, &out,
                    &err, &failure))
            {
                error = "cannot run " + argv.front() + (failure ? ": " + std::string(failure->message) : std::string());
                return nullptr;
            }
            return std::make_unique<Ssh>(pid, in, out, err);
        }
    }

    std::unique_ptr<Transport> MakeLocalTransport(int fd)
    {
        return std::make_unique<Local>(fd);
    }

    std::vector<std::string> SshCommand()
    {
        std::vector<std::string> words;
        const char* custom = g_getenv("GIBSON_SSH");
        std::istringstream in(custom != nullptr ? custom : "");
        std::string word;
        while (in >> word)
        {
            words.push_back(word);
        }
        if (words.empty())
        {
            words.push_back(DefaultSsh);
        }
        return words;
    }

    std::string SshAgentSocket(const char* current, const std::string& runtimeDir)
    {
        if (current != nullptr && *current != '\0')
        {
            return {};
        }
        // GNOME's agent (gcr 4), then the older gnome-keyring's.
        for (const char* name : {"gcr/ssh", "keyring/ssh"})
        {
            const std::string path = runtimeDir + "/" + name;
            if (g_file_test(path.c_str(), G_FILE_TEST_EXISTS))
            {
                return path;
            }
        }
        return {};
    }

    std::string RemoteBridgeCommand()
    {
        // A login that runs one command has a short PATH; Gibson installs to ~/.local/bin.
        return "p=\"$HOME/.local/bin/gibson-attach\"; [ -x \"$p\" ] || p=gibson-attach; exec \"$p\" --stdio";
    }

    std::vector<std::string> SshArguments(const SshPeer& target)
    {
        std::vector<std::string> argv = SshBaseArguments(target);
        argv.push_back("--");
        argv.push_back(target.address);
        argv.push_back(RemoteBridgeCommand());
        return argv;
    }

    std::vector<std::string> SshSftpArguments(const SshPeer& target)
    {
        std::vector<std::string> argv = SshBaseArguments(target);
        // -s asks for a subsystem; "sftp" is the remote word after the address.
        argv.push_back("-s");
        argv.push_back("--");
        argv.push_back(target.address);
        argv.push_back("sftp");
        return argv;
    }

    std::unique_ptr<SshTransport> SshTransport::Start(const SshPeer& target, std::string& error)
    {
        return StartArgv(SshArguments(target), error);
    }

    std::unique_ptr<SshTransport> SshTransport::StartSftp(const SshPeer& target, std::string& error)
    {
        return StartArgv(SshSftpArguments(target), error);
    }

    std::string DescribeSshFailure(const std::string& said, const SshPeer& target)
    {
        const std::string text = Trimmed(said);
        const std::string where = (target.user.empty() ? std::string() : target.user + "@") + target.address;
        if (text.find("Host key verification failed") != std::string::npos || text.find("REMOTE HOST IDENTIFICATION HAS CHANGED") != std::string::npos)
        {
            return "ssh does not trust " + where + "'s host key. Run `ssh " + where + "` once and check it.";
        }
        if (text.find("Permission denied") != std::string::npos)
        {
            return "ssh to " + where + " was refused: it has no key of yours (ssh-copy-id " + where +
                "), or your key has a passphrase and no ssh agent holds it (ssh-add).";
        }
        if (text.find("command not found") != std::string::npos || text.find("No such file") != std::string::npos ||
            text.find("not found") != std::string::npos)
        {
            return "Gibson is not installed for that login on " + where + " (no gibson-attach).";
        }
        if (text.empty())
        {
            return "Could not connect to " + where + " over ssh.";
        }
        const size_t last = text.rfind('\n');
        return last == std::string::npos ? text : text.substr(last + 1);
    }
}
