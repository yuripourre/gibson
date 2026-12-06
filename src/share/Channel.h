#pragma once

// A connection to another Gibson, with blocking framed reads and writes.
// Used from worker threads only. Nothing here encrypts or authenticates:
// it runs over SSH, which does both (see Transport.h). A connection starts
// with each side saying which machine it is (ID), and that id only tells
// machines apart.

#include "Identity.h"
#include "Transport.h"
#include "Wire.h"

#include <glib.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace Gibson
{
    // Named limits for connections.
    constexpr int HandshakeTimeoutSeconds = 8;
    constexpr int IdleTimeoutSeconds = 30;
    constexpr size_t ChunkBytes = 64 * 1024;

    class Channel
    {
    public:
        // `peerAddress` is where the other end is, as text, when known.
        Channel(std::unique_ptr<Transport> transport, std::string peerFingerprint, std::string peerAddress);
        ~Channel();
        Channel(const Channel&) = delete;
        Channel& operator=(const Channel&) = delete;

        const std::string& PeerFingerprint() const { return m_peer; }
        // The other end's address as text, when known.
        const std::string& PeerAddress() const { return m_address; }
        // What it said of itself (its door's name, and the account Gibson runs as there), made
        // safe to show; empty when it said nothing (a program such as gibson-gen).
        const std::string& PeerName() const { return m_name; }
        const std::string& PeerUser() const { return m_user; }

        bool ReadFrame(Fields& fields);
        bool WriteFrame(const Fields& fields);
        bool ReadExactly(char* buffer, size_t length);
        bool WriteAll(const char* data, size_t length);
        // Nothing times out while idle: ssh's keepalive ends dead links.
        void SetIdleForever();
        // A read or write that makes no progress for this long ends the connection.
        void SetTimeout(int seconds);
        // Reads fail once the monotonic clock (g_get_monotonic_time) passes
        // `monotonicUs`, however steadily bytes trickle in; 0 lifts it. For the
        // first frame from a computer, which may otherwise send a byte a minute.
        void SetReadDeadline(int64_t monotonicUs) { m_readDeadline = monotonicUs; }
        // Wakes a blocked read and ends the connection.
        void Close();
        bool Closed() const { return m_closed; }

        // Server side: a connection the bridge made on our socket. It says where the
        // ssh login came from (VIA), then which machine it is (ID); we answer with ours.
        static std::unique_ptr<Channel> Accept(std::unique_ptr<Transport> transport, const Identity& identity);
        // Client side: logs in with ssh and checks it is `expectedFingerprint` that answered.
        static std::unique_ptr<Channel> Connect(const std::string& address, uint16_t port, const std::string& user, const Identity& identity,
            const std::string& expectedFingerprint, std::string& error);
        // Client side, taking whichever Gibson answers (PeerFingerprint says which). Only for asking
        // a computer added by address who it is (HELLO).
        static std::unique_ptr<Channel> ConnectUnpinned(const std::string& address, uint16_t port, const std::string& user, const Identity& identity,
            std::string& error);

        // Watchdog hooks: ends the connection when what it waits on takes too long.
        bool Expired(int64_t nowUs) const;

    private:
        // The ID frame: this computer's id, then its name and account (which may be empty).
        static Fields Hello(const Identity& identity);
        void Learn(const Fields& hello);
        static std::unique_ptr<Channel> Dial(const std::string& address, uint16_t port, const std::string& user, const Identity& identity,
            const std::string& expected, bool pinned, std::string& error);

        std::unique_ptr<Transport> m_transport;
        std::string m_peer;
        std::string m_address;
        std::string m_name;
        std::string m_user;
        std::mutex m_write;
        std::atomic<bool> m_closed{false};
        std::atomic<int64_t> m_readDeadline{0};
        // Seconds a single read or write may wait (0: as long as it takes), and when the one
        // in progress began (0: none is).
        std::atomic<int> m_timeout{0};
        std::atomic<int64_t> m_busySince{0};
    };
}
