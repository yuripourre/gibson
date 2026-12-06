#pragma once

// Accepts connections from other Gibsons on a socket only this user can open,
// handing each to a handler on its own worker thread. There is no port: a
// computer reaches this one by logging in with ssh, and the bridge sshd starts
// (`gibson-attach --stdio`) connects to this socket. Whoever got in through ssh
// is who may connect.

#include "Channel.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace Gibson
{
    // Concurrent connections, in all and from one address.
    constexpr int MaxConnections = 32;
    constexpr int MaxConnectionsPerAddress = 8;
    // How long a computer has to send its first frame, however it trickles in.
    constexpr int FirstFrameSeconds = 10;

    class Listener
    {
    public:
        // Runs on a worker thread; the connection ends when it returns.
        using Handler = std::function<void(Channel& channel, const std::string& address)>;

        Listener() = default;
        ~Listener();
        Listener(const Listener&) = delete;
        Listener& operator=(const Listener&) = delete;

        // Starts listening on the private socket at `path`; false when it cannot be made.
        bool Start(const Identity& identity, Handler handler, const std::string& path);
        void Stop();

    private:
        void Serve();
        void Handle(int fd);
        bool Enter(const std::string& address);
        void Leave(const std::string& address);

        const Identity* m_identity{};
        Handler m_handler;
        std::string m_path;
        int m_listener{-1};
        std::atomic<bool> m_stop{false};
        std::thread m_thread;
        std::mutex m_mutex;
        std::condition_variable m_idle;
        // Connections are shut first, so this is only for a handler that does not come back.
        static constexpr int StopWaitMs = 15000;
        std::set<int> m_open;
        std::map<std::string, int> m_perAddress;
        int m_total{};
    };
}
