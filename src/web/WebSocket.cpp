#include "WebSocket.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        constexpr std::string_view Guid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        constexpr size_t Len16 = 126;
        constexpr size_t Len64 = 127;
        constexpr size_t MaxControlPayload = 125;
    }

    std::string WebSocketAccept(std::string_view key)
    {
        g_autoptr(GChecksum) sum = g_checksum_new(G_CHECKSUM_SHA1);
        g_checksum_update(sum, reinterpret_cast<const guchar*>(key.data()), static_cast<gssize>(key.size()));
        g_checksum_update(sum, reinterpret_cast<const guchar*>(Guid.data()), static_cast<gssize>(Guid.size()));
        guint8 digest[20];
        gsize length = sizeof digest;
        g_checksum_get_digest(sum, digest, &length);
        g_autofree gchar* encoded = g_base64_encode(digest, length);
        return encoded;
    }

    std::string EncodeWsFrame(WsOpcode opcode, std::string_view payload)
    {
        std::string out;
        out.push_back(static_cast<char>(0x80 | static_cast<uint8_t>(opcode)));
        if (payload.size() < Len16)
        {
            out.push_back(static_cast<char>(payload.size()));
        }
        else if (payload.size() <= 0xFFFF)
        {
            out.push_back(static_cast<char>(Len16));
            out.push_back(static_cast<char>(payload.size() >> 8));
            out.push_back(static_cast<char>(payload.size() & 0xFF));
        }
        else
        {
            out.push_back(static_cast<char>(Len64));
            for (int shift = 56; shift >= 0; shift -= 8)
            {
                out.push_back(static_cast<char>((static_cast<uint64_t>(payload.size()) >> shift) & 0xFF));
            }
        }
        out.append(payload);
        return out;
    }

    void WsReader::Feed(std::string_view bytes)
    {
        if (!m_failed)
        {
            m_buffer.append(bytes);
        }
    }

    std::optional<WsFrame> WsReader::Next()
    {
        while (!m_failed)
        {
            if (m_buffer.size() < 2)
            {
                return std::nullopt;
            }
            const auto byte = [&](size_t i) { return static_cast<uint8_t>(m_buffer[i]); };
            const bool fin = byte(0) & 0x80;
            const uint8_t opcode = byte(0) & 0x0F;
            const bool masked = byte(1) & 0x80;
            uint64_t length = byte(1) & 0x7F;
            size_t offset = 2;
            if (byte(0) & 0x70 || !masked)
            {
                m_failed = true;
                return std::nullopt;
            }
            if (length == Len16)
            {
                if (m_buffer.size() < 4)
                {
                    return std::nullopt;
                }
                length = static_cast<uint64_t>(byte(2)) << 8 | byte(3);
                offset = 4;
            }
            else if (length == Len64)
            {
                if (m_buffer.size() < 10)
                {
                    return std::nullopt;
                }
                length = 0;
                for (size_t i = 2; i < 10; ++i)
                {
                    length = length << 8 | byte(i);
                }
                offset = 10;
            }
            const bool control = opcode & 0x8;
            if (length > m_max || (control && (!fin || length > MaxControlPayload)))
            {
                m_failed = true;
                return std::nullopt;
            }
            if (m_buffer.size() < offset + 4 + length)
            {
                return std::nullopt;
            }
            const uint8_t mask[4] = {byte(offset), byte(offset + 1), byte(offset + 2), byte(offset + 3)};
            std::string payload = m_buffer.substr(offset + 4, length);
            for (size_t i = 0; i < payload.size(); ++i)
            {
                payload[i] = static_cast<char>(static_cast<uint8_t>(payload[i]) ^ mask[i % 4]);
            }
            m_buffer.erase(0, offset + 4 + length);

            if (control)
            {
                return WsFrame{static_cast<WsOpcode>(opcode), std::move(payload)};
            }
            if (opcode == static_cast<uint8_t>(WsOpcode::Continuation))
            {
                if (!m_inMessage)
                {
                    m_failed = true;
                    return std::nullopt;
                }
            }
            else if (opcode == static_cast<uint8_t>(WsOpcode::Text) || opcode == static_cast<uint8_t>(WsOpcode::Binary))
            {
                if (m_inMessage)
                {
                    m_failed = true;
                    return std::nullopt;
                }
                m_inMessage = true;
                m_messageKind = static_cast<WsOpcode>(opcode);
                m_message.clear();
            }
            else
            {
                m_failed = true;
                return std::nullopt;
            }
            m_message += payload;
            if (m_message.size() > m_max)
            {
                m_failed = true;
                return std::nullopt;
            }
            if (fin)
            {
                m_inMessage = false;
                return WsFrame{m_messageKind, std::move(m_message)};
            }
        }
        return std::nullopt;
    }
}
