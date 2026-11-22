#pragma once

// One browser connection to the terminal page: TLS over the accepted socket,
// read without blocking and written with a timeout. Everything is called from
// the connection's own thread.

#include <gio/gio.h>

#include <memory>
#include <string>
#include <string_view>

namespace Gibson
{
    // The first byte of every TLS connection (a handshake record). Anything else
    // on the port is a plain http:// request.
    constexpr unsigned char TlsHandshakeByte = 0x16;

    class WebStream
    {
    public:
        // Wraps `connection` (not owned; it must outlive the stream) in TLS
        // with `certificate` and shakes hands, giving up after `timeoutMs` in
        // all. Writes after that time out after `writeTimeoutMs` each. Null when
        // the handshake fails or takes too long.
        static std::unique_ptr<WebStream> Accept(GSocketConnection* connection, GTlsCertificate* certificate, int timeoutMs, int writeTimeoutMs);
        ~WebStream();
        WebStream(const WebStream&) = delete;
        WebStream& operator=(const WebStream&) = delete;

        // False (and Closed() from then on) when it cannot all be sent.
        bool SendAll(std::string_view data);
        // Appends whatever has arrived, waiting up to `timeoutMs` when nothing
        // has. True when something was added. Once the browser closes, or the
        // stream breaks, Closed() is true and nothing more is read.
        bool ReceiveSome(std::string& buffer, int timeoutMs);
        bool Closed() const { return m_closed; }
        // The socket, to wait on beside other descriptors. Nothing decrypted is
        // ever left waiting behind it: ReceiveSome reads all there is.
        int Fd() const;

    private:
        WebStream(GSocketConnection* connection, GIOStream* tls);
        // Reads until nothing more is ready; false once closed.
        bool Drain(std::string& buffer);

        GSocketConnection* m_connection;
        GIOStream* m_tls;
        bool m_closed{};
    };
}
