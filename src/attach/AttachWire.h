#pragma once

// What Gibson and the `gibson-attach` bridge in a terminal window say to each
// other over a local socket: frames of one type byte, a 4-byte big-endian
// length and the payload. Pure functions, so they are tested without a socket.
//
//   to Gibson     I <bytes typed>      S <cols:2><rows:2>
//   to the bridge N <computer's name>  O <bytes to show>  E <exit code:4>  X <why it failed>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    constexpr char AttachInput = 'I';
    constexpr char AttachSize = 'S';
    constexpr char AttachName = 'N';
    constexpr char AttachOutput = 'O';
    constexpr char AttachExit = 'E';
    constexpr char AttachFailure = 'X';

    constexpr size_t AttachHeaderBytes = 5;
    constexpr size_t MaxAttachPayload = 256 * 1024;

    struct AttachFrame
    {
        char type{};
        std::string payload;
    };

    std::string EncodeAttachFrame(char type, std::string_view payload);

    // Takes bytes as they arrive and hands back whole frames.
    class AttachDecoder
    {
    public:
        void Feed(const char* data, size_t length) { m_pending.append(data, length); }
        // The next whole frame, or false when more bytes are needed or the stream is broken.
        bool Next(AttachFrame& frame);
        // A frame announced more than MaxAttachPayload: nothing can be trusted after it.
        bool Broken() const { return m_broken; }

    private:
        std::string m_pending;
        bool m_broken{};
    };

    struct AttachSizeValue
    {
        uint16_t cols{};
        uint16_t rows{};
    };

    std::string SizePayload(uint16_t cols, uint16_t rows);
    std::optional<AttachSizeValue> ParseSizePayload(std::string_view payload);

    std::string ExitPayload(int code);
    std::optional<int> ParseExitPayload(std::string_view payload);
}
