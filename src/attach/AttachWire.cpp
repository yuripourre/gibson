#include "AttachWire.h"

namespace Gibson
{
    namespace
    {
        constexpr int ByteBits = 8;
        constexpr size_t SizeBytes = 4;
        constexpr size_t ExitBytes = 4;
        constexpr unsigned ByteMask = 0xff;

        void PutNumber(std::string& out, uint32_t value, size_t bytes)
        {
            for (size_t i = 0; i < bytes; ++i)
            {
                out += static_cast<char>((value >> (ByteBits * (bytes - 1 - i))) & ByteMask);
            }
        }

        uint32_t GetNumber(std::string_view text, size_t at, size_t bytes)
        {
            uint32_t value = 0;
            for (size_t i = 0; i < bytes; ++i)
            {
                value = (value << ByteBits) | static_cast<unsigned char>(text[at + i]);
            }
            return value;
        }
    }

    std::string EncodeAttachFrame(char type, std::string_view payload)
    {
        std::string out(1, type);
        PutNumber(out, static_cast<uint32_t>(payload.size()), AttachHeaderBytes - 1);
        out.append(payload);
        return out;
    }

    bool AttachDecoder::Next(AttachFrame& frame)
    {
        if (m_broken || m_pending.size() < AttachHeaderBytes)
        {
            return false;
        }
        const size_t length = GetNumber(m_pending, 1, AttachHeaderBytes - 1);
        if (length > MaxAttachPayload)
        {
            m_broken = true;
            return false;
        }
        if (m_pending.size() < AttachHeaderBytes + length)
        {
            return false;
        }
        frame.type = m_pending[0];
        frame.payload = m_pending.substr(AttachHeaderBytes, length);
        m_pending.erase(0, AttachHeaderBytes + length);
        return true;
    }

    std::string SizePayload(uint16_t cols, uint16_t rows)
    {
        std::string out;
        PutNumber(out, cols, SizeBytes / 2);
        PutNumber(out, rows, SizeBytes / 2);
        return out;
    }

    std::optional<AttachSizeValue> ParseSizePayload(std::string_view payload)
    {
        if (payload.size() != SizeBytes)
        {
            return std::nullopt;
        }
        return AttachSizeValue{static_cast<uint16_t>(GetNumber(payload, 0, SizeBytes / 2)),
            static_cast<uint16_t>(GetNumber(payload, SizeBytes / 2, SizeBytes / 2))};
    }

    std::string ExitPayload(int code)
    {
        std::string out;
        PutNumber(out, static_cast<uint32_t>(code), ExitBytes);
        return out;
    }

    std::optional<int> ParseExitPayload(std::string_view payload)
    {
        if (payload.size() != ExitBytes)
        {
            return std::nullopt;
        }
        return static_cast<int>(GetNumber(payload, 0, ExitBytes));
    }
}
