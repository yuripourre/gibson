#pragma once

// Running a command on another computer, as pure encode and parse functions
// (no network), and the two ends of the stream that carries it.
//
//   request   EXEC <name> <command-hex> <cwd-hex> <cols> <rows>     in a terminal there
//             EXECPIPE <name> <command-hex> <cwd-hex>                 on pipes there: no
//                                                                     terminal, every byte as sent
//   reply     OK, or ERR <why>
//   to them   IN <len> + raw bytes, SIZE <cols> <rows>, HUP, EOF (the end of its input)
//   to us     OUT <len> + raw bytes, ERROUT <len> + raw bytes (its standard error, on
//             pipes), EXIT <code>
//
// The command and the folder are hex because a frame's fields have no newlines.

#include "BulkClient.h"
#include "Channel.h"
#include "Peer.h"
#include "Wire.h"

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    constexpr size_t MaxExecChunkBytes = ChunkBytes;
    constexpr int MinTerminalSize = 1;
    constexpr int MaxTerminalCols = 500;
    constexpr int MaxTerminalRows = 200;
    constexpr int DefaultTerminalCols = 80;
    constexpr int DefaultTerminalRows = 24;
    constexpr size_t MaxExecCommandBytes = 64 * 1024;
    constexpr size_t MaxExecNameBytes = 64;
    // What a computer that cannot run commands on pipes answers EXECPIPE with (Windows);
    // a computer from before pipes answers "unknown request".
    constexpr const char* ExecPipesUnsupported = "That computer cannot run commands on pipes.";

    struct ExecRequest
    {
        // What the other computer's user is told.
        std::string name;
        // Empty: their interactive shell.
        std::string command;
        // Empty: their home folder. "~" starts at their home.
        std::string cwd;
        int cols{DefaultTerminalCols};
        int rows{DefaultTerminalRows};
        // No terminal there: its input, output and error are pipes, so bytes go as they are
        // (no echo, no Ctrl+C or Ctrl+D in them) and its error comes back apart (EXECPIPE).
        bool pipes{};
    };

    struct TerminalSize
    {
        int cols{DefaultTerminalCols};
        int rows{DefaultTerminalRows};
    };

    std::string HexEncode(std::string_view bytes);
    // Nullopt for odd length or a character that is not hex.
    std::optional<std::string> HexDecode(std::string_view text);

    TerminalSize ClampSize(long cols, long rows);

    Fields EncodeExecRequest(const ExecRequest& request);
    std::optional<ExecRequest> ParseExecRequest(const Fields& fields);

    // The script a computer runs for a request: into `cwd` ("~" is `home`;
    // empty is `home`), then the command, or an interactive `shell` when the
    // command is empty. Its exit status is the command's.
    std::string RemoteScript(const std::string& cwd, const std::string& command, const std::string& shell, const std::string& home);

    // The argv that starts `script` in `shell`, inside its own systemd user
    // scope `unit` when `useScope`: an interactive shell for a terminal, a
    // login shell (the same environment, no terminal wanted) for pipes.
    std::vector<std::string> RemoteArgv(const std::string& shell, const std::string& script, const std::string& unit, bool useScope,
        bool interactive = true);

    // The ways a stream frame can go, from the side that reads it.
    struct ExecInput
    {
        enum class Kind
        {
            Data,
            Size,
            Hangup,
            // The end of its input (on pipes): it reads end of file, and goes on.
            EndOfInput,
        };
        Kind kind{Kind::Hangup};
        std::string data;
        TerminalSize size;
    };

    struct ExecOutput
    {
        enum class Kind
        {
            Data,
            // What it wrote to its standard error (on pipes).
            ErrorData,
            Exit,
        };
        Kind kind{Kind::Exit};
        std::string data;
        int exitCode{};
    };

    // Reading what the other side wrote; false when the stream ended or is broken.
    bool ReadExecInput(Channel& channel, ExecInput& input);
    bool ReadExecOutput(Channel& channel, ExecOutput& output);
    bool WriteExecInput(Channel& channel, const ExecInput& input);
    bool WriteExecOutput(Channel& channel, const ExecOutput& output);

    // CMDS: the list of shared commands as a reply, and back. A command that
    // is too long, or has a bad id, is left out; so is everything past the limit.
    Fields EncodeCommandList(const std::vector<PeerCommand>& commands);
    std::vector<PeerCommand> ParseCommandList(const Fields& reply);

    // What to run on this computer, and what to tell the user about it.
    struct ExecSettings
    {
        // Whether paired computers may run commands here at all.
        // Changes while running (the menu toggles it), read by worker threads.
        std::atomic<bool> enabled{};
        // Wrap the command in a systemd user scope (off in tests, which have no user
        // manager, and on macOS, which has no systemd).
#ifdef __APPLE__
        bool useScope{false};
#else
        bool useScope{true};
#endif
        // A paired computer started something (a worker thread).
        std::function<void(const std::string& peer, const std::string& name)> started;
    };

    // The client end of a running command: used from worker threads only,
    // one thread writing and one reading.
    class ExecStream
    {
    public:
        ExecStream(TrackedChannel channel)
            : m_channel{std::move(channel)}
        {
            m_channel->SetIdleForever();
        }

        bool Write(const ExecInput& input) { return WriteExecInput(*m_channel, input); }
        bool Read(ExecOutput& output) { return ReadExecOutput(*m_channel, output); }
        // Ends the stream and wakes whoever is blocked on it.
        void Close() { m_channel->Close(); }

    private:
        TrackedChannel m_channel;
    };
}
