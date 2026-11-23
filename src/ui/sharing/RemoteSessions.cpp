#include "RemoteSessions.h"

#include "ExePath.h"
#include "LocalApi.h"

#include <glib/gstdio.h>
#ifndef _WIN32
#include <unistd.h>
#else
#include <windows.h>
#endif

#include <algorithm>
#include <iostream>

namespace Gibson
{
    namespace
    {
#ifdef _WIN32
        constexpr const char* AttachProgram = "gibson-attach.exe";
#else
        constexpr const char* AttachProgram = "gibson-attach";
#endif
        constexpr const char* SocketFolder = "gibson";
        constexpr mode_t PrivateFolderMode = 0700;
        constexpr int PollMs = 200;
        // How long the terminal has to start and attach.
        constexpr int AttachTimeoutMs = 30000;
        constexpr size_t ReadBytes = 16 * 1024;
        constexpr const char* Lost = "connection lost";

        std::string SocketPathFor(unsigned counter)
        {
            g_autofree char* folder = g_build_filename(g_get_user_runtime_dir(), SocketFolder, nullptr);
            g_mkdir_with_parents(folder, PrivateFolderMode);
#ifdef _WIN32
            const unsigned pid = GetCurrentProcessId();
#else
            const unsigned pid = static_cast<unsigned>(getpid());
#endif
            return std::string(folder) + "/remote-" + std::to_string(pid) + "-" + std::to_string(counter) + ".sock";
        }
    }

    std::string AttachProgramPath()
    {
        const std::string self = ExecutablePath();
        if (!self.empty())
        {
            g_autofree char* folder = g_path_get_dirname(self.c_str());
            g_autofree char* beside = g_build_filename(folder, AttachProgram, nullptr);
            if (g_file_test(beside, G_FILE_TEST_IS_EXECUTABLE))
            {
                return beside;
            }
        }
        return AttachProgram;
    }

    std::string AttachCommand(const std::string& program, const std::string& socketPath)
    {
        g_autofree char* quotedProgram = g_shell_quote(program.c_str());
        g_autofree char* quotedSocket = g_shell_quote(socketPath.c_str());
#ifdef _WIN32
        return std::string("& ") + quotedProgram + " " + quotedSocket;
#else
        return std::string("exec ") + quotedProgram + " " + quotedSocket;
#endif
    }

    struct RemoteSessions::Session
    {
        std::shared_ptr<ExecStream> stream;
        std::string socketPath;
        std::string computer;
        int listener{-1};
        std::atomic<bool> stop{false};
        std::atomic<bool> finished{false};
        std::thread thread;
    };

    RemoteSessions::RemoteSessions(AppContext& app, ShareHost& host, const PeerDirectory& peers)
        : m_app{app}
        , m_host{host}
        , m_peers{peers}
    {
    }

    RemoteSessions::~RemoteSessions()
    {
        CloseAll();
    }

    void RemoteSessions::CloseAll()
    {
        for (auto& session : m_sessions)
        {
            session->stop = true;
            session->stream->Close();
        }
        for (auto& session : m_sessions)
        {
            if (session->thread.joinable())
            {
                session->thread.join();
            }
        }
        m_sessions.clear();
    }

    void RemoteSessions::Reap()
    {
        m_sessions.erase(std::remove_if(m_sessions.begin(), m_sessions.end(),
                             [](std::unique_ptr<Session>& session) {
                                 if (!session->finished)
                                 {
                                     return false;
                                 }
                                 session->thread.join();
                                 return true;
                             }),
            m_sessions.end());
    }

    void RemoteSessions::Run(const std::string& fingerprint, const std::string& id, ExecRequest request,
        std::function<void(const std::string&)> failed)
    {
        ShareService* service = m_host.Service();
        if (service == nullptr)
        {
            failed("Sharing is off.");
            return;
        }
        if (const CommandState* state = m_app.commands.State(id); state && state->Active())
        {
            // Its window was closed, but the shell there runs on in tmux: show it again.
            g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
            const std::string error = m_app.commands.Reopen(id, G_APP_LAUNCH_CONTEXT(context));
            if (!error.empty())
            {
                failed(error == "already running" ? "Already running in a terminal" : error);
            }
            return;
        }
        const ExecRequest sent = request;
        service->OpenExec(fingerprint, std::move(request),
            [this, fingerprint, id, name = sent.name, failed = std::move(failed), alive = m_host.Alive()](std::shared_ptr<ExecStream> stream,
                const std::string& error) {
                if (alive.expired())
                {
                    return;
                }
                if (!stream)
                {
                    failed(error);
                    return;
                }
                Start(fingerprint, id, name, std::move(stream), failed);
            });
    }

    void RemoteSessions::Start(const std::string& fingerprint, const std::string& id, const std::string& name, std::shared_ptr<ExecStream> stream,
        const std::function<void(const std::string&)>& failed)
    {
        Reap();
        auto session = std::make_unique<Session>();
        session->stream = std::move(stream);
        session->computer = m_peers.NameOf(fingerprint);
        session->socketPath = SocketPathFor(++m_counter);
        session->listener = ListenPrivate(session->socketPath);
        if (session->listener < 0)
        {
            session->stream->Close();
            failed("Cannot make the socket for the terminal.");
            return;
        }
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        const std::string label = (name.empty() ? "terminal" : name) + " on " + session->computer;
        const std::string error = m_app.commands.Run(id, label, AttachCommand(AttachProgramPath(), session->socketPath), "",
            G_APP_LAUNCH_CONTEXT(context));
        if (!error.empty())
        {
            session->stream->Close();
            CloseLocal(session->listener);
            UnlinkLocal(session->socketPath);
            failed(error);
            return;
        }
        Session* raw = session.get();
        session->thread = std::thread([raw] {
            Bridge(*raw);
            raw->finished = true;
        });
        m_sessions.push_back(std::move(session));
    }

    // Waits for the terminal to attach, then carries bytes both ways until either side ends.
    void RemoteSessions::Bridge(Session& session)
    {
        int fd = -1;
        for (int waited = 0; waited < AttachTimeoutMs && !session.stop && fd < 0; waited += PollMs)
        {
            if (WaitLocal(session.listener, PollMs) > 0)
            {
                const int accepted = AcceptLocal(session.listener);
                if (accepted >= 0 && FromThisUser(accepted))
                {
                    fd = accepted;
                }
                else if (accepted >= 0 && accepted != session.listener)
                {
                    CloseLocal(accepted);
                }
            }
        }
        CloseLocal(session.listener);
        UnlinkLocal(session.socketPath);
        if (fd < 0)
        {
            // The terminal never came (closed, or never started): end the command there.
            session.stream->Write({ExecInput::Kind::Hangup, {}, {}});
            session.stream->Close();
            return;
        }

        ExecStream& stream = *session.stream;
        std::atomic<bool> done{false};
        SendAllFd(fd, EncodeAttachFrame(AttachName, session.computer));
        std::thread output([&] {
            ExecOutput out;
            bool exited = false;
            while (!done && stream.Read(out))
            {
                if (out.kind == ExecOutput::Kind::Exit)
                {
                    exited = true;
                    SendAllFd(fd, EncodeAttachFrame(AttachExit, ExitPayload(out.exitCode)));
                    break;
                }
                if (!SendAllFd(fd, EncodeAttachFrame(AttachOutput, out.data)))
                {
                    break;
                }
            }
            if (!exited && !done)
            {
                SendAllFd(fd, EncodeAttachFrame(AttachFailure, std::string(Lost)));
            }
            done = true;
            ShutdownLocal(fd);
        });

        AttachDecoder decoder;
        char buffer[ReadBytes];
        bool terminalGone = false;
        while (!done && !session.stop && !terminalGone)
        {
            if (WaitLocal(fd, PollMs) <= 0)
            {
                continue;
            }
            const int got = ReadLocal(fd, buffer, sizeof(buffer));
            if (got <= 0)
            {
                terminalGone = true;
                break;
            }
            decoder.Feed(buffer, static_cast<size_t>(got));
            AttachFrame frame;
            while (decoder.Next(frame))
            {
                if (frame.type == AttachInput)
                {
                    stream.Write({ExecInput::Kind::Data, std::move(frame.payload), {}});
                }
                else if (frame.type == AttachSize)
                {
                    if (const auto size = ParseSizePayload(frame.payload))
                    {
                        stream.Write({ExecInput::Kind::Size, {}, ClampSize(size->cols, size->rows)});
                    }
                }
            }
            if (decoder.Broken())
            {
                terminalGone = true;
            }
        }
        // The window closed (or Gibson is going): hang up there, which ends the command.
        if (!done)
        {
            stream.Write({ExecInput::Kind::Hangup, {}, {}});
        }
        done = true;
        stream.Close();
        output.join();
        CloseLocal(fd);
    }
}
