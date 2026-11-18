// gibson-attach <pipe>: the terminal end of a command on another computer.
// The local end is the named pipe Gibson is listening on. The console is put
// in raw mode; resize, input and output are the same attach frames as on Linux.

#include "AttachWire.h"
#include "LocalApi.h"

#include <windows.h>

#include <cstdio>
#include <string>

namespace
{
    using namespace Gibson;

    constexpr size_t ReadBytes = 16 * 1024;
    constexpr int FailureStatus = 1;
    constexpr int UsageStatus = 2;
    constexpr int ExitStatusMask = 0xff;
    constexpr int PollMs = 50;
    constexpr const char* Dim = "\033[2m";
    constexpr const char* Reset = "\033[0m";

    class RawConsole
    {
    public:
        RawConsole()
        {
            m_input = GetStdHandle(STD_INPUT_HANDLE);
            m_output = GetStdHandle(STD_OUTPUT_HANDLE);
            if (GetConsoleMode(m_input, &m_saved) != FALSE)
            {
                DWORD raw = m_saved;
                raw &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT);
                raw |= ENABLE_VIRTUAL_TERMINAL_INPUT;
                m_active = SetConsoleMode(m_input, raw) != FALSE;
            }
            DWORD output = 0;
            if (GetConsoleMode(m_output, &output) != FALSE)
            {
                SetConsoleMode(m_output, output | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
            }
        }

        ~RawConsole() { Restore(); }

        void Restore()
        {
            if (m_active)
            {
                SetConsoleMode(m_input, m_saved);
                m_active = false;
            }
        }

        HANDLE Input() const { return m_input; }

    private:
        HANDLE m_input{INVALID_HANDLE_VALUE};
        HANDLE m_output{INVALID_HANDLE_VALUE};
        DWORD m_saved{};
        bool m_active{};
    };

    bool SendSize(int pipe)
    {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info) == FALSE)
        {
            return true;
        }
        const int cols = info.srWindow.Right - info.srWindow.Left + 1;
        const int rows = info.srWindow.Bottom - info.srWindow.Top + 1;
        if (cols <= 0 || rows <= 0)
        {
            return true;
        }
        const std::string frame = EncodeAttachFrame(AttachSize, SizePayload(cols, rows));
        return SendAllFd(pipe, frame);
    }

    int Say(const std::string& text, int status)
    {
        const std::string line = std::string("\r\n") + Dim + text + Reset + "\r\n";
        DWORD wrote = 0;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line.data(), static_cast<DWORD>(line.size()), &wrote, nullptr);
        return status;
    }
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: gibson-attach <socket>\n");
        return UsageStatus;
    }
    const int pipe = Gibson::ConnectLocal(argv[1]);
    if (pipe < 0)
    {
        std::fprintf(stderr, "gibson-attach: cannot reach Gibson at %s\n", argv[1]);
        return FailureStatus;
    }
    RawConsole console;
    if (!SendSize(pipe))
    {
        Gibson::CloseLocal(pipe);
        return FailureStatus;
    }

    Gibson::AttachDecoder decoder;
    std::string computer = "the other computer";
    bool typing = true;
    int lastCols = 0;
    int lastRows = 0;
    char buffer[ReadBytes];
    while (true)
    {
        if (Gibson::WaitLocal(pipe, PollMs) > 0)
        {
            const int got = Gibson::ReadLocal(pipe, buffer, sizeof(buffer));
            if (got <= 0)
            {
                console.Restore();
                Gibson::CloseLocal(pipe);
                return Say("[connection to " + computer + " lost]", FailureStatus);
            }
            decoder.Feed(buffer, static_cast<size_t>(got));
            Gibson::AttachFrame frame;
            while (decoder.Next(frame))
            {
                switch (frame.type)
                {
                case Gibson::AttachName:
                    computer = frame.payload;
                    break;
                case Gibson::AttachOutput:
                {
                    DWORD wrote = 0;
                    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), frame.payload.data(), static_cast<DWORD>(frame.payload.size()), &wrote, nullptr);
                    break;
                }
                case Gibson::AttachFailure:
                    console.Restore();
                    Gibson::CloseLocal(pipe);
                    return Say("[" + frame.payload + "]", FailureStatus);
                case Gibson::AttachExit:
                {
                    const int code = Gibson::ParseExitPayload(frame.payload).value_or(FailureStatus);
                    console.Restore();
                    Gibson::CloseLocal(pipe);
                    return Say("[ended on " + computer + " with " + std::to_string(code) + "]", code & ExitStatusMask);
                }
                default:
                    break;
                }
            }
            if (decoder.Broken())
            {
                console.Restore();
                Gibson::CloseLocal(pipe);
                return Say("[Gibson sent something this bridge does not understand]", FailureStatus);
            }
        }
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info) != FALSE)
        {
            const int cols = info.srWindow.Right - info.srWindow.Left + 1;
            const int rows = info.srWindow.Bottom - info.srWindow.Top + 1;
            if (cols != lastCols || rows != lastRows)
            {
                lastCols = cols;
                lastRows = rows;
                if (!SendSize(pipe))
                {
                    Gibson::CloseLocal(pipe);
                    return FailureStatus;
                }
            }
        }
        if (!typing)
        {
            continue;
        }
        DWORD available = 0;
        if (GetNumberOfConsoleInputEvents(console.Input(), &available) == FALSE || available == 0)
        {
            continue;
        }
        DWORD got = 0;
        if (ReadFile(console.Input(), buffer, sizeof(buffer), &got, nullptr) == FALSE || got == 0)
        {
            typing = false;
            continue;
        }
        const std::string frame = Gibson::EncodeAttachFrame(Gibson::AttachInput, std::string_view(buffer, got));
        if (!Gibson::SendAllFd(pipe, frame))
        {
            Gibson::CloseLocal(pipe);
            return Say("[connection to Gibson lost]", FailureStatus);
        }
    }
}
