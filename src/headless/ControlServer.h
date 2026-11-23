#pragma once

// Serves the control socket (Control.h) on a thread of its own. Each request
// is answered on the main loop, where the pairing queue and the service live.

#include "Control.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace Gibson
{
    class ControlServer
    {
    public:
        // Main thread.
        using Handler = std::function<ControlAnswer(const ControlRequest&)>;

        ControlServer() = default;
        ~ControlServer() { Stop(); }
        ControlServer(const ControlServer&) = delete;
        ControlServer& operator=(const ControlServer&) = delete;

        // False when the socket cannot be made.
        bool Start(const std::string& path, Handler handler);
        // Stops listening and removes the socket. Main thread.
        void Stop();

    private:
        void Serve();
        void Answer(int fd);
        // Runs the handler on the main loop and waits for it (a little).
        std::optional<ControlAnswer> AskMainLoop(const ControlRequest& request);

        std::string m_path;
        Handler m_handler;
        int m_listener{-1};
        std::atomic<bool> m_stop{false};
        std::thread m_thread;
        // Expires on Stop, so a request still queued on the main loop is dropped.
        std::shared_ptr<int> m_alive;
        // What the socket's thread hands its requests (set before it starts, never changed while it runs).
        std::weak_ptr<int> m_serving;
    };
}
