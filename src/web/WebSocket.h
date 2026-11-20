#pragma once

// WebSocket (RFC 6455) as a server needs it: the handshake answer and frames.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // The Sec-WebSocket-Accept answering a client's Sec-WebSocket-Key.
    std::string WebSocketAccept(std::string_view key);

    enum class WsOpcode : uint8_t
    {
        Continuation = 0x0,
        Text = 0x1,
        Binary = 0x2,
        Close = 0x8,
        Ping = 0x9,
        Pong = 0xA,
    };

    // One whole message or control frame, unmasked.
    struct WsFrame
    {
        WsOpcode opcode{WsOpcode::Binary};
        std::string payload;
    };

    // A frame as the server sends it (never masked).
    std::string EncodeWsFrame(WsOpcode opcode, std::string_view payload);

    // Reads the frames a client sends (always masked), from whatever bytes arrive.
    // Fragmented messages are joined. A protocol error or a message over
    // `maxMessage` bytes ends it: Failed() is then true and nothing more is read.
    class WsReader
    {
    public:
        explicit WsReader(size_t maxMessage = 1 << 20)
            : m_max{maxMessage}
        {
        }

        void Feed(std::string_view bytes);
        std::optional<WsFrame> Next();
        bool Failed() const { return m_failed; }

    private:
        size_t m_max;
        std::string m_buffer;
        std::string m_message;
        WsOpcode m_messageKind{WsOpcode::Text};
        bool m_inMessage{};
        bool m_failed{};
    };
}
