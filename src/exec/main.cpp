// gibson-exec: runs a command on a paired computer and shows what it writes.
// Like gibson-gen it asks the running Gibson who is paired and where (over its
// private socket), then talks to that computer itself with this computer's
// identity, so the other side sees the same paired fingerprint.

#include "BulkClient.h"
#include "Channel.h"
#include "ExePath.h"
#include "ExecCli.h"
#include "GenCli.h"
#include "Identity.h"
#include "LocalApi.h"
#include "RemoteExec.h"

#include <glib.h>

#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <memory>
#include <thread>

namespace
{
    using namespace Gibson;

    int CannotRun(const std::string& why)
    {
        std::fprintf(stderr, "gibson-exec: %s\n", why.c_str());
        return ExecCannotRun;
    }

    std::string IdentityPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_data_dir(), "gibson", "identity", nullptr);
        return path;
    }

    bool WriteAll(int fd, const std::string& bytes)
    {
        size_t done = 0;
        while (done < bytes.size())
        {
            const ssize_t n = write(fd, bytes.data() + done, bytes.size() - done);
            if (n <= 0)
            {
                return false;
            }
            done += static_cast<size_t>(n);
        }
        return true;
    }

    // Puts the terminal in raw mode for as long as it lives, so keys go there as typed.
    class RawTerminal
    {
    public:
        explicit RawTerminal(bool wanted)
        {
            if (wanted && tcgetattr(STDIN_FILENO, &m_saved) == 0)
            {
                termios raw = m_saved;
                cfmakeraw(&raw);
                m_active = tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
            }
        }
        ~RawTerminal()
        {
            if (m_active)
            {
                tcsetattr(STDIN_FILENO, TCSANOW, &m_saved);
            }
        }

    private:
        termios m_saved{};
        bool m_active{};
    };

    int Peers(const ExecCommandLine& line)
    {
        std::vector<ApiPeer> peers;
        std::string error;
        if (!AskPeers(ApiSocketPath(), peers, error))
        {
            return CannotRun(error);
        }
        std::fputs((line.json ? PeersJson(peers) : PeersTable(peers)).c_str(), stdout);
        return 0;
    }

    int Run(const ExecCommandLine& line)
    {
        std::vector<ApiPeer> peers;
        std::string error;
        if (!AskPeers(ApiSocketPath(), peers, error))
        {
            return CannotRun(error);
        }
        const ApiPeer* peer = FindPeer(peers, line.peer, error);
        if (!peer)
        {
            return CannotRun(error);
        }
        if (!peer->online || peer->address.empty() || peer->port == 0)
        {
            return CannotRun(peer->name + " is offline.");
        }
        if (!g_tls_backend_supports_tls(g_tls_backend_get_default()))
        {
            return CannotRun("no TLS support (install glib-networking)");
        }
        Identity identity;
        if (!identity.Load(IdentityPath()))
        {
            return CannotRun("cannot read this computer's identity in " + IdentityPath() + " (start Gibson with sharing on once)");
        }
        std::string why;
        std::unique_ptr<Channel> channel(Channel::Connect(peer->address, peer->port, identity, peer->fingerprint, why));
        if (!channel)
        {
            return CannotRun("Cannot connect to " + peer->name + ": " + why);
        }

        const bool tty = line.tty.value_or(isatty(STDIN_FILENO) != 0);
        ExecRequest request;
        request.name = "gibson-exec";
        request.command = line.command;
        request.cwd = line.cwd;
        winsize size{};
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0 && size.ws_row > 0)
        {
            const TerminalSize clamped = ClampSize(size.ws_col, size.ws_row);
            request.cols = clamped.cols;
            request.rows = clamped.rows;
        }
        // Without a terminal here, none there either: the command runs on pipes, so what
        // is piped in reaches it byte for byte and its error stays apart from its output.
        request.pipes = !tty;
        Fields reply;
        bool started = BulkClient::Exchange(*channel, EncodeExecRequest(request), reply);
        if (!started && request.pipes &&
            (BulkClient::ReasonOf(reply) == "unknown request" || BulkClient::ReasonOf(reply) == ExecPipesUnsupported))
        {
            // A computer from before pipes (or one that has none): in a terminal there, as before.
            std::fprintf(stderr, "gibson-exec: %s runs it in a terminal (no pipes there): input goes over as typed.\n", peer->name.c_str());
            request.pipes = false;
            started = BulkClient::Exchange(*channel, EncodeExecRequest(request), reply);
        }
        if (!started)
        {
            return CannotRun(peer->name + ": " + BulkClient::ReasonOf(reply));
        }
        channel->SetIdleForever();
        const bool pipes = request.pipes;

        // Standard input goes over: on pipes as it is, ending with the end of input; in a
        // terminal as typed, its end Ctrl+D there.
        std::thread([&channel, tty, pipes] {
            pollfd watch{STDIN_FILENO, POLLIN, 0};
            char buffer[4096];
            while (poll(&watch, 1, -1) >= 0)
            {
                const ssize_t n = read(STDIN_FILENO, buffer, sizeof buffer);
                if (n <= 0)
                {
                    if (pipes)
                    {
                        WriteExecInput(*channel, {ExecInput::Kind::EndOfInput, {}, {}});
                    }
                    else if (!tty)
                    {
                        WriteExecInput(*channel, {ExecInput::Kind::Data, "\x04\x04", {}});
                    }
                    return;
                }
                ExecInput input;
                input.kind = ExecInput::Kind::Data;
                input.data.assign(buffer, static_cast<size_t>(n));
                if (!WriteExecInput(*channel, input))
                {
                    return;
                }
            }
        }).detach();

        RawTerminal raw(tty);
        ExecOutput output;
        while (ReadExecOutput(*channel, output))
        {
            if (output.kind == ExecOutput::Kind::Exit)
            {
                return output.exitCode;
            }
            if (!WriteAll(output.kind == ExecOutput::Kind::ErrorData ? STDERR_FILENO : STDOUT_FILENO, output.data))
            {
                return ExecCannotRun;
            }
        }
        return CannotRun("The connection was lost.");
    }
}

int main(int argc, char** argv)
{
    Gibson::UseBundledGioModules();
    signal(SIGPIPE, SIG_IGN);
    std::string error;
    const std::optional<ExecCommandLine> line = ParseExecCommandLine(std::vector<std::string>(argv + 1, argv + argc), error);
    if (!line)
    {
        std::fprintf(stderr, "gibson-exec: %s\n%s", error.c_str(), ExecUsage().c_str());
        return ExecUsageStatus;
    }
    switch (line->verb)
    {
    case ExecCommandLine::Verb::Peers:
        return Peers(*line);
    case ExecCommandLine::Verb::Run:
        return Run(*line);
    case ExecCommandLine::Verb::Help:
        std::fputs(ExecUsage().c_str(), stdout);
        return 0;
    }
    return ExecUsageStatus;
}
