// gibson-gen: runs asset generation jobs on a paired computer, attached or
// detached (start, jobs, attach, fetch, cancel, remove). It asks the
// running Gibson who is paired and where (over its private socket), then
// talks to that computer itself, with this computer's identity, so the other
// side sees the same paired fingerprint as for everything else.

#include "Channel.h"
#include "GenCli.h"
#include "Generation.h"
#include "Identity.h"
#include "LocalApi.h"

#include <glib.h>

#include <pthread.h>
#include <signal.h>

#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <memory>
#include <thread>

namespace
{
    using namespace Gibson;

    constexpr const char* AppFolder = "gibson";
    constexpr const char* IdentityFolder = "identity";

    int CannotRun(const std::string& why)
    {
        std::fprintf(stderr, "gibson-gen: %s\n", why.c_str());
        return GenCannotRun;
    }

    // Where Gibson keeps this computer's certificate and key (see ShareHost).
    std::string IdentityPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_data_dir(), AppFolder, IdentityFolder, nullptr);
        return path;
    }

    // A pinned connection to the paired computer `query` names; null (and why) when there is none.
    std::unique_ptr<Channel> ConnectTo(const std::string& query, const Identity& identity, std::string& error)
    {
        std::vector<ApiPeer> peers;
        if (!AskPeers(ApiSocketPath(), peers, error))
        {
            return nullptr;
        }
        const ApiPeer* peer = FindPeer(peers, query, error);
        if (!peer)
        {
            return nullptr;
        }
        if (!peer->online || peer->address.empty() || peer->port == 0)
        {
            error = peer->name + " is offline.";
            return nullptr;
        }
        std::string why;
        std::unique_ptr<Channel> channel(Channel::Connect(peer->address, peer->port, identity, peer->fingerprint, why));
        if (!channel)
        {
            error = "Cannot connect to " + peer->name + ": " + why;
        }
        return channel;
    }

    bool LoadIdentity(Identity& identity, std::string& error)
    {
        if (!g_tls_backend_supports_tls(g_tls_backend_get_default()))
        {
            error = "no TLS support (install glib-networking)";
            return false;
        }
        if (!identity.Load(IdentityPath()))
        {
            error = "cannot read this computer's identity in " + IdentityPath() + " (start Gibson with sharing on once)";
            return false;
        }
        return true;
    }

    int Peers(const GenCommandLine& line)
    {
        std::vector<ApiPeer> peers;
        std::string error;
        if (!AskPeers(ApiSocketPath(), peers, error))
        {
            return CannotRun(error);
        }
        const std::string text = line.json ? PeersJson(peers) : PeersTable(peers);
        std::fputs(text.c_str(), stdout);
        return 0;
    }

    int Caps(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        if (!LoadIdentity(identity, error))
        {
            return CannotRun(error);
        }
        std::unique_ptr<Channel> channel = ConnectTo(line.peer, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        // The worker gets a while to answer; the handshake already proved the link.
        channel->SetIdleForever();
        Fields reply;
        if (!channel->WriteFrame({"GENCAPS"}) || !channel->ReadFrame(reply))
        {
            return CannotRun("The connection was lost.");
        }
        const std::optional<std::string> caps = ParseGenCapsReply(reply);
        if (!caps)
        {
            return CannotRun(reply.size() > 1 && reply[0] == "ERR" ? reply[1] : "That computer did not answer.");
        }
        std::fputs(caps->c_str(), stdout);
        std::fputc('\n', stdout);
        return 0;
    }

    int Status(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        if (!LoadIdentity(identity, error))
        {
            return CannotRun(error);
        }
        std::unique_ptr<Channel> channel = ConnectTo(line.peer, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        Fields reply;
        if (!channel->WriteFrame({"GENSTATUS"}) || !channel->ReadFrame(reply))
        {
            return CannotRun("The connection was lost.");
        }
        const std::optional<GenStatusReply> status = ParseGenStatusReply(reply);
        if (!status)
        {
            return CannotRun(reply.size() > 1 && reply[0] == "ERR" ? reply[1] : "That computer did not answer.");
        }
        std::fputs((line.json ? status->json : status->text).c_str(), stdout);
        std::fputc('\n', stdout);
        return 0;
    }

    // Loads this computer's identity and connects to the peer the line names; null (and why) otherwise.
    std::unique_ptr<Channel> Open(const GenCommandLine& line, Identity& identity, std::string& error)
    {
        return LoadIdentity(identity, error) ? ConnectTo(line.peer, identity, error) : nullptr;
    }

    std::string Ordinal(int n)
    {
        const int tens = n % 100;
        const char* suffix = (tens >= 11 && tens <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
        return std::to_string(n) + suffix;
    }

    // An older Gibson there took the job without what it needs.
    void SayNeedsDropped(const GenCommandLine& line)
    {
        std::fprintf(stderr, "gibson-gen: %s's Gibson is older and runs one job at a time: --needs %s was left out\n", line.peer.c_str(),
            JoinGenNeeds(line.needs).c_str());
    }

    int Start(const GenCommandLine& line)
    {
        GenRequest request;
        request.label = line.label.empty() ? DefaultGenLabel(line.spec) : line.label;
        request.needs = line.needs;
        g_autofree char* spec = nullptr;
        gsize specSize = 0;
        if (!g_file_get_contents(line.spec.c_str(), &spec, &specSize, nullptr))
        {
            return CannotRun("cannot read " + line.spec);
        }
        request.spec.assign(spec, specSize);
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        const GenStartOutcome started = GenJob(*channel).Start(request, line.inputs);
        if (started.needsDropped)
        {
            SayNeedsDropped(line);
        }
        if (!started.ok)
        {
            return CannotRun(started.error);
        }
        // The id alone on stdout, for scripts; the rest for people.
        std::printf("%s\n", started.id.c_str());
        const std::string where = started.position == 0 ? "started" : "queued, " + Ordinal(started.position) + " in line";
        std::fprintf(stderr, "gibson-gen: %s on %s. Follow it with `gibson-gen attach --peer %s %s`, get its files with `gibson-gen fetch --peer %s %s --out <dir>`.\n",
            where.c_str(), line.peer.c_str(), line.peer.c_str(), started.id.c_str(), line.peer.c_str(), started.id.c_str());
        return 0;
    }

    int Jobs(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        GenStatusReply jobs;
        if (!AskGenJobs(*channel, jobs, error))
        {
            return CannotRun(error);
        }
        std::fputs((line.json ? jobs.json : jobs.text).c_str(), stdout);
        std::fputc('\n', stdout);
        return 0;
    }

    int Attach(const GenCommandLine& line, const sigset_t& signals)
    {
        // Ctrl+C only stops following: the job goes on there, and says where to pick up again.
        std::atomic<uint64_t> next{line.from};
        std::thread watcher([&] {
            int signal = 0;
            if (sigwait(&signals, &signal) == 0 && signal != SIGUSR1)
            {
                std::fprintf(stderr, "gibson-gen: stopped following; it goes on there (gibson-gen attach --peer %s %s --from %llu)\n",
                    line.peer.c_str(), line.id.c_str(), static_cast<unsigned long long>(next.load()));
                _exit(130);
            }
        });
        auto finish = [&](int status) {
            pthread_kill(watcher.native_handle(), SIGUSR1);
            watcher.join();
            return status;
        };
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel)
        {
            return finish(CannotRun(error));
        }
        const GenOutcome outcome = GenJob(*channel).Attach(
            line.id, line.from,
            [&](const GenAttachReply& reply) {
                if (reply.phase == GenJobPhase::Queued)
                {
                    std::fprintf(stderr, "gibson-gen: %s is %s in line; waiting for it to start\n", line.id.c_str(), Ordinal(reply.position).c_str());
                }
            },
            [&](const std::string& text) {
                std::fputs(text.c_str(), stderr);
                std::fputc('\n', stderr);
                ++next;
            });
        finish(0);
        if (!outcome.done)
        {
            return CannotRun(outcome.error);
        }
        return outcome.exitCode;
    }

    int Fetch(const GenCommandLine& line)
    {
        if (g_mkdir_with_parents(line.out.c_str(), 0777) != 0 || !g_file_test(line.out.c_str(), G_FILE_TEST_IS_DIR))
        {
            return CannotRun("cannot make " + line.out);
        }
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        const GenOutcome outcome = GenJob(*channel).Fetch(line.id, !line.keep, line.out);
        if (!outcome.files.empty())
        {
            std::fprintf(stderr, "gibson-gen: %zu file%s in %s\n", outcome.files.size(), outcome.files.size() == 1 ? "" : "s", line.out.c_str());
        }
        if (!outcome.done)
        {
            return CannotRun(outcome.error);
        }
        return outcome.exitCode;
    }

    int Cancel(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        const std::optional<GenJobPhase> phase = CancelGenJob(*channel, line.id, error);
        if (!phase)
        {
            return CannotRun(error);
        }
        if (*phase == GenJobPhase::Running)
        {
            std::fprintf(stderr, "gibson-gen: %s is still stopping\n", line.id.c_str());
        }
        else
        {
            std::fprintf(stderr, "gibson-gen: %s %s\n", line.id.c_str(), std::string(GenJobPhaseName(*phase)).c_str());
        }
        return 0;
    }

    int Remove(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel || !RemoveGenJob(*channel, line.id, error))
        {
            return CannotRun(error);
        }
        return 0;
    }

    int Run(const GenCommandLine& line, const sigset_t& signals)
    {
        // Ctrl+C asks the other computer to stop and waits for its answer; a second
        // one gives up. Before there is a job, it just ends.
        std::atomic<GenJob*> current{nullptr};
        std::atomic<Channel*> connection{nullptr};
        std::thread watcher([&] {
            int cancels = 0;
            int signal = 0;
            while (sigwait(&signals, &signal) == 0 && signal != SIGUSR1)
            {
                GenJob* job = current;
                if (job == nullptr)
                {
                    _exit(CannotRun("cancelled"));
                }
                if (++cancels == 1)
                {
                    std::fputs("gibson-gen: cancelling (Ctrl+C again to stop waiting)\n", stderr);
                    job->Cancel();
                }
                else
                {
                    connection.load()->Close();
                }
            }
        });
        auto finish = [&](int status) {
            current = nullptr;
            pthread_kill(watcher.native_handle(), SIGUSR1);
            watcher.join();
            return status;
        };

        GenRequest request;
        request.label = line.label.empty() ? DefaultGenLabel(line.spec) : line.label;
        request.needs = line.needs;
        g_autofree char* spec = nullptr;
        gsize specSize = 0;
        if (!g_file_get_contents(line.spec.c_str(), &spec, &specSize, nullptr))
        {
            return finish(CannotRun("cannot read " + line.spec));
        }
        request.spec.assign(spec, specSize);
        if (g_mkdir_with_parents(line.out.c_str(), 0777) != 0 || !g_file_test(line.out.c_str(), G_FILE_TEST_IS_DIR))
        {
            return finish(CannotRun("cannot make " + line.out));
        }
        Identity identity;
        std::string error;
        if (!LoadIdentity(identity, error))
        {
            return finish(CannotRun(error));
        }
        std::unique_ptr<Channel> channel = ConnectTo(line.peer, identity, error);
        if (!channel)
        {
            return finish(CannotRun(error));
        }

        GenJob job(*channel);
        connection = channel.get();
        current = &job;
        const GenOutcome outcome = job.Run(request, line.inputs, line.out, [](const std::string& text) {
            std::fputs(text.c_str(), stderr);
            std::fputc('\n', stderr);
        });
        finish(0);
        if (outcome.needsDropped)
        {
            SayNeedsDropped(line);
        }
        if (!outcome.done)
        {
            return CannotRun(outcome.error);
        }
        return outcome.exitCode;
    }
}

int main(int argc, char** argv)
{
    signal(SIGPIPE, SIG_IGN);
    std::string error;
    const std::optional<GenCommandLine> line = ParseGenCommandLine(std::vector<std::string>(argv + 1, argv + argc), error);
    if (!line)
    {
        std::fprintf(stderr, "gibson-gen: %s\n%s", error.c_str(), GenUsage().c_str());
        return GenUsageStatus;
    }
    // A job hears Ctrl+C on a thread of its own: blocked everywhere else from
    // before any thread exists. Elsewhere it simply ends the program.
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGUSR1);
    if (line->verb == GenCommandLine::Verb::Run || line->verb == GenCommandLine::Verb::Attach)
    {
        pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    }
    switch (line->verb)
    {
    case GenCommandLine::Verb::Peers:
        return Peers(*line);
    case GenCommandLine::Verb::Caps:
        return Caps(*line);
    case GenCommandLine::Verb::Status:
        return Status(*line);
    case GenCommandLine::Verb::Run:
        return Run(*line, signals);
    case GenCommandLine::Verb::Start:
        return Start(*line);
    case GenCommandLine::Verb::Jobs:
        return Jobs(*line);
    case GenCommandLine::Verb::Attach:
        return Attach(*line, signals);
    case GenCommandLine::Verb::Fetch:
        return Fetch(*line);
    case GenCommandLine::Verb::Cancel:
        return Cancel(*line);
    case GenCommandLine::Verb::Remove:
        return Remove(*line);
    case GenCommandLine::Verb::Help:
        std::fputs(GenUsage().c_str(), stdout);
        return 0;
    }
    return GenUsageStatus;
}
