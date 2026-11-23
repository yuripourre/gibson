#pragma once

// A TLS connection to another Gibson, with blocking framed reads and writes.
// Used from worker threads only. Both ends pin the other's certificate.

#include "Identity.h"
#include "Wire.h"

#include <gio/gio.h>

#include <atomic>
#include <mutex>
#include <string>

namespace Gibson
{
    // Named limits for connections.
    constexpr int HandshakeTimeoutSeconds = 8;
    constexpr int IdleTimeoutSeconds = 30;
    // Kernel keepalive: a dead peer is noticed in idle + interval * count seconds.
    constexpr int KeepIdleSeconds = 10;
    constexpr int KeepIntervalSeconds = 5;
    constexpr int KeepCount = 3;
    constexpr size_t ChunkBytes = 64 * 1024;

    class Channel
    {
    public:
        // Takes over `tls` (and its base connection). `peerFingerprint` is the
        // certificate the other end presented.
        Channel(GIOStream* tls, GSocketConnection* base, std::string peerFingerprint);
        ~Channel();
        Channel(const Channel&) = delete;
        Channel& operator=(const Channel&) = delete;

        const std::string& PeerFingerprint() const { return m_peer; }
        // The other end's IPv4 address as text, when known.
        std::string PeerAddress() const;

        bool ReadFrame(Fields& fields);
        bool WriteFrame(const Fields& fields);
        bool ReadExactly(char* buffer, size_t length);
        bool WriteAll(const char* data, size_t length);
        // Nothing times out while idle: the kernel's keepalive ends dead links.
        void SetIdleForever();
        void SetTimeout(int seconds);
        // Reads fail once the monotonic clock (g_get_monotonic_time) passes
        // `monotonicUs`, however steadily bytes trickle in; 0 lifts it. For the
        // first frame from a stranger, which may otherwise send a byte a minute.
        void SetReadDeadline(int64_t monotonicUs) { m_readDeadline = monotonicUs; }
        // Wakes a blocked read and ends the connection.
        void Close();
        bool Closed() const { return m_closed; }

        // Server side: a handshake on an accepted connection. Any certificate is
        // accepted at this level; the caller decides what the fingerprint may do.
        static Channel* Accept(GSocketConnection* connection, const Identity& identity);
        // Client side: connects and checks the certificate is `expectedFingerprint`.
        static Channel* Connect(const std::string& address, uint16_t port, const Identity& identity, const std::string& expectedFingerprint,
            std::string& error);
        // Client side, taking whatever certificate the other end shows (PeerFingerprint
        // says which). Only for asking a computer added by address who it is (HELLO):
        // nothing it says is trusted until pairing, and every later connection is pinned.
        static Channel* ConnectUnpinned(const std::string& address, uint16_t port, const Identity& identity, std::string& error);

    private:
        static void EnableKeepalive(GSocket* socket);
        // `expected` empty with `pinned` false takes any valid certificate.
        static Channel* Dial(const std::string& address, uint16_t port, const Identity& identity, const std::string& expected, bool pinned,
            std::string& error);

        GIOStream* m_tls{};
        GSocketConnection* m_base{};
        std::string m_peer;
        std::mutex m_write;
        std::atomic<bool> m_closed{false};
        std::atomic<int64_t> m_readDeadline{0};
    };
}
