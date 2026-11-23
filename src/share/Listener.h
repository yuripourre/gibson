#pragma once

// Accepts TLS connections from other Gibsons on ListenPort, or an ephemeral
// port when that is taken, handing
// each to a handler on its own worker thread. Needs the main loop running.

#include "Channel.h"

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace Gibson
{
    // Concurrent connections, in all and from one address.
    constexpr int MaxConnections = 32;
    constexpr int MaxConnectionsPerAddress = 8;
    // Of those, how many may be computers that are not paired (pairing, HELLO):
    // the rest stay free for paired ones whatever strangers do.
    constexpr int MaxStrangerConnections = 8;
    // How long a stranger has to send its first frame, however it trickles in.
    constexpr int StrangerFirstFrameSeconds = 10;

    class Listener
    {
    public:
        // Runs on a worker thread; the connection ends when it returns.
        using Handler = std::function<void(Channel& channel, const std::string& address)>;

        Listener() = default;
        ~Listener();
        Listener(const Listener&) = delete;
        Listener& operator=(const Listener&) = delete;

        // Starts listening, on `preferred` if it is free; returns the port, or 0.
        uint16_t Start(const Identity& identity, Handler handler, uint16_t preferred = 0);
        void Stop();

    private:
        static gboolean OnRun(GThreadedSocketService* service, GSocketConnection* connection, GObject* source, gpointer data);
        bool Enter(const std::string& address);
        void Leave(const std::string& address);

        GSocketService* m_service{};
        const Identity* m_identity{};
        Handler m_handler;
        std::mutex m_mutex;
        std::condition_variable m_idle;
        static constexpr int StopWaitMs = 1500;
        std::map<std::string, int> m_perAddress;
        int m_total{};
    };
}
