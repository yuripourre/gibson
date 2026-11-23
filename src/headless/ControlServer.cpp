#include "ControlServer.h"

#include "LocalApi.h"

#include <glib.h>

#include <sys/socket.h>
#include <sys/time.h>

#include <chrono>
#include <future>

namespace Gibson
{
    namespace
    {
        constexpr int PollMs = 200;
        constexpr int RequestTimeoutMs = 2000;
        constexpr int SendTimeoutSeconds = 5;
        constexpr int MainLoopWaitMs = 3000;
        constexpr size_t MaxRequestBytes = 128;

        struct Job
        {
            std::weak_ptr<int> alive;
            ControlServer::Handler* handler;
            ControlRequest request;
            std::promise<ControlAnswer> answer;
        };
    }

    bool ControlServer::Start(const std::string& path, Handler handler)
    {
        Stop();
        m_listener = ListenPrivate(path);
        if (m_listener < 0)
        {
            return false;
        }
        m_path = path;
        m_handler = std::move(handler);
        m_alive = std::make_shared<int>(0);
        m_serving = m_alive;
        m_stop = false;
        m_thread = std::thread([this] { Serve(); });
        return true;
    }

    void ControlServer::Stop()
    {
        m_alive.reset();
        m_stop = true;
        if (m_thread.joinable())
        {
            m_thread.join();
        }
        if (m_listener >= 0)
        {
            CloseLocal(m_listener);
            m_listener = -1;
            UnlinkLocal(m_path);
        }
    }

    void ControlServer::Serve()
    {
        while (!m_stop)
        {
            if (WaitLocal(m_listener, PollMs) <= 0)
            {
                continue;
            }
            const int fd = AcceptLocal(m_listener);
            if (fd < 0)
            {
                continue;
            }
            // The socket is private already; this is the second lock on the door.
            if (FromThisUser(fd))
            {
                Answer(fd);
            }
            CloseLocal(fd);
        }
    }

    void ControlServer::Answer(int fd)
    {
        std::string request;
        char buffer[MaxRequestBytes];
        for (int waited = 0; waited < RequestTimeoutMs && request.find('\n') == std::string::npos && request.size() <= MaxRequestBytes;
             waited += PollMs)
        {
            if (WaitLocal(fd, PollMs) <= 0)
            {
                continue;
            }
            const int got = ReadLocal(fd, buffer, sizeof(buffer));
            if (got <= 0)
            {
                return;
            }
            request.append(buffer, static_cast<size_t>(got));
        }
        const size_t newline = request.find('\n');
        if (newline == std::string::npos)
        {
            return;
        }
        const std::optional<ControlRequest> parsed = ParseControlRequest(std::string_view(request).substr(0, newline));
        std::optional<ControlAnswer> answer;
        if (!parsed)
        {
            answer = ControlAnswer{false, "Not a request headless Gibson knows.", {}};
        }
        else
        {
            answer = AskMainLoop(*parsed);
        }
        if (!answer)
        {
            return;
        }
        timeval timeout{SendTimeoutSeconds, 0};
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
        SendAllFd(fd, EncodeControlAnswer(*answer));
    }

    std::optional<ControlAnswer> ControlServer::AskMainLoop(const ControlRequest& request)
    {
        auto* job = new Job{m_serving, &m_handler, request, {}};
        std::future<ControlAnswer> answer = job->answer.get_future();
        // A source, not g_main_context_invoke: that runs it right here when the loop is not iterating at that moment.
        GSource* source = g_idle_source_new();
        g_source_set_priority(source, G_PRIORITY_DEFAULT);
        g_source_set_callback(
            source,
            [](gpointer data) -> gboolean {
                auto* job = static_cast<Job*>(data);
                if (job->alive.lock())
                {
                    job->answer.set_value((*job->handler)(job->request));
                }
                return G_SOURCE_REMOVE;
            },
            job, [](gpointer data) { delete static_cast<Job*>(data); });
        g_source_attach(source, nullptr);
        g_source_unref(source);
        if (answer.wait_for(std::chrono::milliseconds(MainLoopWaitMs)) != std::future_status::ready)
        {
            return std::nullopt;
        }
        try
        {
            return answer.get();
        }
        catch (const std::future_error&)
        {
            // Dropped unanswered: the server is stopping.
            return std::nullopt;
        }
    }
}
