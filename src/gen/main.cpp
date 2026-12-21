// gibson-gen: runs asset generation jobs on a paired computer, attached or
// detached (start, jobs, attach, fetch, cancel, remove). It asks the
// running Gibson who is paired and where (over its private socket), then
// talks to that computer itself, with this computer's identity, so the other
// side sees the same paired fingerprint as for everything else.

#include "Channel.h"
#include "ExePath.h"
#include "GenCli.h"
#include "Generation.h"
#include "Identity.h"
#include "LocalApi.h"

#include <glib.h>

#ifndef _WIN32
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#else
#include <windows.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#ifdef _WIN32
std::atomic<bool> g_consoleStop{false};
BOOL WINAPI OnConsoleStop(DWORD)
{
    g_consoleStop = true;
    return TRUE;
}
#endif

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
        std::unique_ptr<Channel> channel(Channel::Connect(peer->address, peer->port, peer->user, identity, peer->fingerprint, why));
        if (!channel)
        {
            error = "Cannot connect to " + peer->name + ": " + why;
        }
        return channel;
    }

    bool LoadIdentity(Identity& identity, std::string& error)
    {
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

    // How long each computer gets to say how busy it is, for --peer auto and offers.
    constexpr int AutoAskSeconds = 6;

    // Every paired computer online, and its room as its GENSTATUS says (none when
    // it refused, generate being off there, or did not answer), sorted by name.
    std::vector<GenOffer> AskRooms(const std::vector<ApiPeer>& peers, const Identity& identity)
    {
        std::vector<GenOffer> offers;
        std::mutex mutex;
        std::vector<std::thread> asking;
        for (const ApiPeer& peer : peers)
        {
            if (!peer.online || peer.address.empty() || peer.port == 0)
            {
                continue;
            }
            asking.emplace_back([&, peer] {
                GenOffer offer{peer, std::nullopt, {}};
                std::string why;
                std::unique_ptr<Channel> channel(Channel::Connect(peer.address, peer.port, peer.user, identity, peer.fingerprint, why));
                Fields reply;
                if (!channel)
                {
                    offer.why = "cannot connect: " + why;
                }
                else
                {
                    channel->SetTimeout(AutoAskSeconds);
                    if (!channel->WriteFrame({"GENSTATUS"}) || !channel->ReadFrame(reply))
                    {
                        offer.why = "did not answer";
                    }
                    else
                    {
                        // Refused (generate is off there), or an older Gibson with no slots to read.
                        const std::optional<GenStatusReply> status = ParseGenStatusReply(reply);
                        offer.room = status ? ParseGenRoom(status->json) : std::nullopt;
                        if (!offer.room)
                        {
                            offer.why = status || IsUnknownRequest(reply) ? "an older Gibson: says nothing of its slots"
                                                                          : "takes no jobs: " + GenReplyError(reply);
                        }
                    }
                }
                std::lock_guard lock(mutex);
                offers.push_back(std::move(offer));
            });
        }
        for (std::thread& thread : asking)
        {
            thread.join();
        }
        // The same order each time, whoever answered first.
        std::sort(offers.begin(), offers.end(), [](const GenOffer& a, const GenOffer& b) { return a.peer.name < b.peer.name; });
        return offers;
    }

    int Offers(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        if (!LoadIdentity(identity, error))
        {
            return CannotRun(error);
        }
        std::vector<ApiPeer> peers;
        if (!AskPeers(ApiSocketPath(), peers, error))
        {
            return CannotRun(error);
        }
        const std::vector<GenOffer> offers = AskRooms(peers, identity);
        if (offers.empty() && !line.json)
        {
            std::fputs("No paired computer is online (gibson-gen peers lists them).\n", stderr);
            return 0;
        }
        const std::string text = line.json ? OffersJson(offers) : OffersText(offers);
        std::fputs(text.c_str(), stdout);
        return 0;
    }

    // What the job requires: --requires and the spec's "requires" together. False and why when the spec's are bad.
    bool JobRequires(const GenCommandLine& line, const std::string& spec, std::vector<std::string>& required, std::string& error)
    {
        const std::optional<std::vector<std::string>> inSpec = GenSpecRequires(spec, error);
        if (!inSpec)
        {
            error = line.spec + ": " + error;
            return false;
        }
        required = MergeGenNeeds(line.required, *inSpec);
        if (required.size() > MaxGenRequires)
        {
            error = "a job may require " + std::to_string(MaxGenRequires) + " capabilities at most";
            return false;
        }
        return true;
    }

    // --peer auto: the paired computer with room for this job, named in `line.peer`
    // from now on (its fingerprint added to `tried`), leaving out those already
    // `tried`. False and why when none can take it.
    bool ChooseAutoPeer(GenCommandLine& line, std::string& error, std::vector<std::string>& tried)
    {
        Identity identity;
        if (!LoadIdentity(identity, error))
        {
            return false;
        }
        std::vector<ApiPeer> peers;
        if (!AskPeers(ApiSocketPath(), peers, error))
        {
            return false;
        }
        std::vector<std::string> needs = line.needs;
        std::vector<std::string> required = line.required;
        if (!line.spec.empty())
        {
            g_autofree char* spec = nullptr;
            if (g_file_get_contents(line.spec.c_str(), &spec, nullptr, nullptr))
            {
                if (needs.empty())
                {
                    needs = SpecNeeds(spec);
                }
                if (!JobRequires(line, spec, required, error))
                {
                    return false;
                }
            }
        }
        std::vector<GenCandidate> candidates;
        for (GenOffer& offer : AskRooms(peers, identity))
        {
            const bool avoided = std::any_of(line.avoid.begin(), line.avoid.end(), [&](const std::string& name) {
                return name == offer.peer.name || (name.size() >= 4 && offer.peer.fingerprint.rfind(name, 0) == 0);
            });
            if (offer.room && !avoided && std::find(tried.begin(), tried.end(), offer.peer.fingerprint) == tried.end())
            {
                candidates.push_back({std::move(offer.peer), std::move(*offer.room)});
            }
        }
        if (candidates.empty() && (!tried.empty() || !line.avoid.empty()))
        {
            error = "No other paired computer online takes jobs now.";
            return false;
        }
        if (candidates.empty())
        {
            error = "No paired computer online takes jobs now (it needs generate=true and a gen-command; gibson-gen peers lists the computers).";
            return false;
        }
        if (std::none_of(candidates.begin(), candidates.end(), [&](const GenCandidate& candidate) { return OffersAll(candidate.room, required); }))
        {
            error = NoOffererText(candidates, required);
            return false;
        }
        const int chosen = PickPeer(candidates, needs, required);
        if (chosen < 0)
        {
            std::string wanted;
            for (const std::string& need : needs)
            {
                wanted += (wanted.empty() ? "" : ", ") + need;
            }
            error = std::string(required.empty() ? "None of the computers online" : "None of the computers online that offer what it requires") +
                    " allows what this job needs (" + wanted + ").";
            return false;
        }
        const GenCandidate& pick = candidates[static_cast<size_t>(chosen)];
        // By name when that names only it, as people would type it later; else by fingerprint.
        std::string unused;
        const ApiPeer* named = FindPeer(peers, pick.peer.name, unused);
        line.peer = named != nullptr && named->fingerprint == pick.peer.fingerprint ? pick.peer.name : pick.peer.fingerprint;
        tried.push_back(pick.peer.fingerprint);
        std::fprintf(stderr, "gibson-gen: auto: %s (%s)\n", line.peer.c_str(), GenRoomText(pick.room).c_str());
        return true;
    }

    // --peer auto, after the computer chosen could not take the job (`why`): the next
    // one, at most MaxAutoTries in all. False when there is none (with why on stderr).
    bool ChooseAgain(GenCommandLine& line, const std::string& why, std::vector<std::string>& tried)
    {
        if (static_cast<int>(tried.size()) >= MaxAutoTries)
        {
            return false;
        }
        std::fprintf(stderr, "gibson-gen: %s could not take it (%s); trying another computer\n", line.peer.c_str(), why.c_str());
        std::string error;
        if (!ChooseAutoPeer(line, error, tried))
        {
            std::fprintf(stderr, "gibson-gen: %s\n", error.c_str());
            return false;
        }
        return true;
    }

    // Before a job that requires capabilities goes out on `channel`: whether that
    // computer offers them all, by its GENSTATUS. False and why when it does not,
    // or says nothing of capabilities (an older Gibson).
    bool CheckOffers(Channel& channel, const std::string& name, const std::vector<std::string>& required, std::string& error)
    {
        if (required.empty())
        {
            return true;
        }
        Fields reply;
        if (!channel.WriteFrame({"GENSTATUS"}) || !channel.ReadFrame(reply))
        {
            error = "The connection was lost.";
            return false;
        }
        const std::optional<GenStatusReply> status = ParseGenStatusReply(reply);
        if (!status && !IsUnknownRequest(reply))
        {
            error = GenReplyError(reply);
            return false;
        }
        // An older Gibson (no GENSTATUS, or no slots in it) says nothing of capabilities.
        const std::optional<GenRoom> room = status ? ParseGenRoom(status->json) : std::nullopt;
        error = OffersRefusal(name, room.value_or(GenRoom{}), required);
        return error.empty();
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

    int Start(GenCommandLine line, std::vector<std::string>* tried)
    {
        GenRequest request;
        request.label = line.label.empty() ? DefaultGenLabel(line.spec) : line.label;
        request.needs = line.needs;
        request.required = line.required;
        g_autofree char* spec = nullptr;
        gsize specSize = 0;
        if (!g_file_get_contents(line.spec.c_str(), &spec, &specSize, nullptr))
        {
            return CannotRun("cannot read " + line.spec);
        }
        request.spec.assign(spec, specSize);
        Identity identity;
        std::string error;
        std::vector<std::string> required;
        if (!JobRequires(line, request.spec, required, error))
        {
            return CannotRun(error);
        }
        GenStartOutcome started;
        while (true)
        {
            // --peer auto (`tried`): a computer that could not take it in passes it on to the next.
            std::unique_ptr<Channel> channel = Open(line, identity, error);
            if (!channel || !CheckOffers(*channel, line.peer, required, error))
            {
                if (tried != nullptr && ChooseAgain(line, error, *tried))
                {
                    continue;
                }
                return CannotRun(error);
            }
            started = GenJob(*channel).Start(request, line.inputs);
            if (started.needsDropped)
            {
                SayNeedsDropped(line);
            }
            if (started.ok)
            {
                break;
            }
            // Sent in full and the answer lost: it may be in line there, so it goes nowhere else.
            if (!started.sent && tried != nullptr && ChooseAgain(line, started.error, *tried))
            {
                continue;
            }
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

#ifndef _WIN32
    int Attach(const GenCommandLine& line, const sigset_t& signals)
#else
    int Attach(const GenCommandLine& line)
#endif
    {
        // Ctrl+C only stops following: the job goes on there, and says where to pick up again.
        std::atomic<uint64_t> next{line.from};
        std::atomic<bool> stopWatcher{false};
        std::thread watcher([&] {
#ifdef _WIN32
            while (!stopWatcher)
            {
                if (!g_consoleStop.exchange(false))
                {
                    Sleep(50);
                    continue;
                }
#else
            int signal = 0;
            if (sigwait(&signals, &signal) == 0 && signal != SIGUSR1)
            {
#endif
                std::fprintf(stderr, "gibson-gen: stopped following; it goes on there (gibson-gen attach --peer %s %s --from %llu)\n",
                    line.peer.c_str(), line.id.c_str(), static_cast<unsigned long long>(next.load()));
                _exit(130);
#ifndef _WIN32
            }
#else
            }
#endif
        });
        auto finish = [&](int status) {
#ifdef _WIN32
            stopWatcher = true;
#else
            pthread_kill(watcher.native_handle(), SIGUSR1);
#endif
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

    int StopService(const GenCommandLine& line)
    {
        Identity identity;
        std::string error;
        std::unique_ptr<Channel> channel = Open(line, identity, error);
        if (!channel)
        {
            return CannotRun(error);
        }
        // Its stop command may take a while.
        channel->SetIdleForever();
        std::string output;
        const std::optional<int> code = StopGenService(*channel, line.service, output, error);
        if (!code)
        {
            return CannotRun(error);
        }
        if (!output.empty())
        {
            std::fputs(output.c_str(), stdout);
            std::fputc('\n', stdout);
        }
        std::fprintf(stderr, "gibson-gen: %s's stop command exited with %d\n", line.service.c_str(), *code);
        return *code;
    }

#ifndef _WIN32
    int Run(GenCommandLine line, std::vector<std::string>* tried, const sigset_t& signals)
#else
    int Run(GenCommandLine line, std::vector<std::string>* tried)
#endif
    {
        // Ctrl+C asks the other computer to stop and waits for its answer; a second
        // one gives up. Before there is a job, it just ends.
        std::atomic<GenJob*> current{nullptr};
        std::atomic<Channel*> connection{nullptr};
        std::atomic<bool> stopWatcher{false};
        std::thread watcher([&] {
            int cancels = 0;
#ifdef _WIN32
            while (!stopWatcher)
            {
                if (!g_consoleStop.exchange(false))
                {
                    Sleep(50);
                    continue;
                }
#else
            int signal = 0;
            while (sigwait(&signals, &signal) == 0 && signal != SIGUSR1)
            {
#endif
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
#ifndef _WIN32
            }
#else
            }
#endif
        });
        auto finish = [&](int status) {
            current = nullptr;
#ifdef _WIN32
            stopWatcher = true;
#else
            pthread_kill(watcher.native_handle(), SIGUSR1);
#endif
            watcher.join();
            return status;
        };

        GenRequest request;
        request.label = line.label.empty() ? DefaultGenLabel(line.spec) : line.label;
        request.needs = line.needs;
        request.required = line.required;
        g_autofree char* spec = nullptr;
        gsize specSize = 0;
        if (!g_file_get_contents(line.spec.c_str(), &spec, &specSize, nullptr))
        {
            return finish(CannotRun("cannot read " + line.spec));
        }
        request.spec.assign(spec, specSize);
        std::vector<std::string> required;
        {
            std::string why;
            if (!JobRequires(line, request.spec, required, why))
            {
                return finish(CannotRun(why));
            }
        }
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
        std::unique_ptr<Channel> channel;
        std::unique_ptr<GenJob> job;
        GenOutcome outcome;
        while (true)
        {
            // --peer auto (`tried`): a computer that could not take it in passes it on to the next.
            channel = ConnectTo(line.peer, identity, error);
            if (!channel || !CheckOffers(*channel, line.peer, required, error))
            {
                if (tried != nullptr && ChooseAgain(line, error, *tried))
                {
                    continue;
                }
                return finish(CannotRun(error));
            }
            job = std::make_unique<GenJob>(*channel);
            connection = channel.get();
            current = job.get();
            outcome = job->Run(request, line.inputs, line.out, [](const std::string& text) {
                std::fputs(text.c_str(), stderr);
                std::fputc('\n', stderr);
            });
            // Refused (busy, or what it requires is not offered there) or lost before all of it went:
            // nothing ran there, so the next computer may take it.
            if (outcome.done || outcome.sent || tried == nullptr || !ChooseAgain(line, outcome.error, *tried))
            {
                break;
            }
            current = nullptr;
            connection = nullptr;
        }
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

#ifdef _WIN32
int SuperviseMain(int argc, char** argv);
#endif

int main(int argc, char** argv)
{
    Gibson::UseBundledGioModules();
#ifdef _WIN32
    if (argc >= 5 && std::strcmp(argv[1], "supervise") == 0)
    {
        return SuperviseMain(argc, argv);
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    std::string error;
    std::optional<GenCommandLine> line = ParseGenCommandLine(std::vector<std::string>(argv + 1, argv + argc), error);
    if (!line)
    {
        std::fprintf(stderr, "gibson-gen: %s\n%s", error.c_str(), GenUsage().c_str());
        return GenUsageStatus;
    }
    // --peer auto: the computers tried so far, for passing a job on that one could not take.
    std::vector<std::string> tried;
    std::vector<std::string>* autoTried = nullptr;
    if (line->peer == AutoPeer)
    {
        if (line->verb != GenCommandLine::Verb::Run && line->verb != GenCommandLine::Verb::Start)
        {
            std::fprintf(stderr, "gibson-gen: --peer auto chooses a computer for run and start; name the computer for the rest\n");
            return GenUsageStatus;
        }
        if (!ChooseAutoPeer(*line, error, tried))
        {
            return CannotRun(error);
        }
        autoTried = &tried;
    }
#ifndef _WIN32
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
#else
    if (line->verb == GenCommandLine::Verb::Run || line->verb == GenCommandLine::Verb::Attach)
    {
        SetConsoleCtrlHandler(OnConsoleStop, TRUE);
    }
#endif
    switch (line->verb)
    {
    case GenCommandLine::Verb::Peers:
        return Peers(*line);
    case GenCommandLine::Verb::Offers:
        return Offers(*line);
    case GenCommandLine::Verb::Caps:
        return Caps(*line);
    case GenCommandLine::Verb::Status:
        return Status(*line);
    case GenCommandLine::Verb::Run:
#ifndef _WIN32
        return Run(*line, autoTried, signals);
#else
        return Run(*line, autoTried);
#endif
    case GenCommandLine::Verb::Start:
        return Start(*line, autoTried);
    case GenCommandLine::Verb::Jobs:
        return Jobs(*line);
    case GenCommandLine::Verb::Attach:
#ifndef _WIN32
        return Attach(*line, signals);
#else
        return Attach(*line);
#endif
    case GenCommandLine::Verb::Fetch:
        return Fetch(*line);
    case GenCommandLine::Verb::Cancel:
        return Cancel(*line);
    case GenCommandLine::Verb::Remove:
        return Remove(*line);
    case GenCommandLine::Verb::StopService:
        return StopService(*line);
    case GenCommandLine::Verb::Help:
        std::fputs(GenUsage().c_str(), stdout);
        return 0;
    }
    return GenUsageStatus;
}
