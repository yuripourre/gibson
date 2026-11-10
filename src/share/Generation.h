#pragma once

// Generating assets on another computer: a program there (the worker named by
// `gen-command`) runs a job and its files come back. As pure encode and parse
// functions (no network), and the asking end of the stream.
//
//   request   GENCAPS                                   reply OK <caps-json-hex>, or ERR <why>
//   request   GEN <label-hex> <spec-json-hex> <inputs>  reply OK, or ERR <why>
//   to them   FILE <name-hex> <size> + raw bytes (each input), CANCEL
//   to us     LOG <line-hex>, then FILE <name-hex> <size> + raw bytes (each file in out/),
//             and DONE <exit-code>; or FAIL <why-hex> instead
//
// Text is hex because a frame's fields have no newlines.

#include "Channel.h"
#include "Wire.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // The spec and the caps travel hex-encoded in one frame, so each is at most
    // half of it (less room for the other fields).
    constexpr size_t MaxGenSpecBytes = 500 * 1024;
    constexpr size_t MaxGenCapsBytes = 500 * 1024;
    constexpr size_t MaxGenLabelBytes = 128;
    constexpr size_t MaxGenLogLineBytes = 8 * 1024;
    constexpr size_t MaxGenReasonBytes = 4 * 1024;
    constexpr uint64_t MaxGenInputBytes = 2ull * 1024 * 1024 * 1024;
    constexpr uint64_t MaxGenOutputBytes = 8ull * 1024 * 1024 * 1024;
    // Files each way, so a listing or a loop of tiny files stays bounded.
    constexpr int MaxGenFiles = 256;
    constexpr int DefaultGenTimeoutSeconds = 3600;
    constexpr int MaxGenExitCode = 255;

    struct GenRequest
    {
        // Shown to the other computer's user ("Generating <label> for <computer>").
        std::string label;
        // spec.json, as it is written into the job folder.
        std::string spec;
        // How many FILE frames follow the OK.
        int inputs{};
    };

    // A name in a job folder: one plain file name (see ValidFileName: no slash,
    // not empty, no leading dot or control characters, at most 255 bytes).
    bool ValidGenName(std::string_view name);

    Fields EncodeGenRequest(const GenRequest& request);
    // Nullopt (and why, as the caller is told) for a request that cannot be taken.
    std::optional<GenRequest> ParseGenRequest(const Fields& fields, std::string& error);

    Fields EncodeGenCapsReply(const std::string& caps);
    std::optional<std::string> ParseGenCapsReply(const Fields& reply);

    // A frame of the stream after the OK, from either side.
    struct GenFrame
    {
        enum class Kind
        {
            File,
            Log,
            Cancel,
            Done,
            Fail,
        };
        Kind kind{Kind::Fail};
        // The file's name, the log line, or why it failed.
        std::string text;
        // File: the bytes that follow the frame.
        uint64_t size{};
        int exitCode{};
    };

    Fields EncodeGenFrame(const GenFrame& frame);
    // Nullopt for anything else, a bad name, or a size past MaxGenOutputBytes.
    // Log lines and reasons are made safe to show.
    std::optional<GenFrame> ParseGenFrame(const Fields& fields);

    // The script the worker runs as, in the user's shell: `command verb arg`,
    // with what it writes on fd 3 and 4 as its stdout and stderr, so whatever
    // the shell's own startup files print is not mistaken for the worker's.
    std::string GenWorkerScript(const std::string& command, const std::string& verb, const std::string& argument);
    // The argv that runs `script` in `shell` as a login shell with the rc files read.
    std::vector<std::string> GenWorkerArgv(const std::string& shell, const std::string& script);

    // Bytes as they come from a pipe, in lines: split on \n and \r (a progress
    // bar redraws with \r), empty lines dropped, long ones cut at MaxGenLogLineBytes.
    class LineSplitter
    {
    public:
        void Feed(std::string_view bytes, const std::function<void(std::string)>& line);
        // What is left without an end of line.
        void Flush(const std::function<void(std::string)>& line);

    private:
        std::string m_pending;
    };

    // A file a job made, ready to send.
    struct GenOutput
    {
        std::string name;
        uint64_t size{};
    };

    // The plain files directly in `folder` with valid names, sorted by name;
    // links, folders and anything else are left out. False (and `error`) when
    // they add up to more than MaxGenOutputBytes or MaxGenFiles.
    bool ListGenOutputs(const std::string& folder, std::vector<GenOutput>& outputs, std::string& error);

    // Removes `path` and everything under it, without following links.
    void RemoveTree(const std::string& path);

    // Sends a FILE frame and the bytes of `path` (opened without following links).
    bool SendGenFile(Channel& channel, const std::string& path, const std::string& name, uint64_t size);
    // Reads `size` raw bytes into a new file `path` (mode 0600); false when the
    // stream broke or the file could not be written (the stream is then out of step).
    bool ReceiveGenFile(Channel& channel, const std::string& path, uint64_t size, std::string& error);

    // How a job ended, from the asking side.
    struct GenOutcome
    {
        // DONE came: `exitCode` is the worker's.
        bool done{};
        int exitCode{};
        // Otherwise why it could not run or did not finish.
        std::string error;
        // Names of the files written into the out folder.
        std::vector<std::string> files;
    };

    // The asking end of one job on a connected channel. Run() is used from one
    // thread; Cancel() may come from any other.
    class GenJob
    {
    public:
        explicit GenJob(Channel& channel)
            : m_channel{channel}
        {
        }

        // Sends the request and `inputs` (paths; each goes by its base name),
        // then reads log lines (to `log`) and files (into `outFolder`) until the
        // job ends.
        GenOutcome Run(const GenRequest& request, const std::vector<std::string>& inputs, const std::string& outFolder,
            const std::function<void(const std::string&)>& log);

        // Asks the other end to stop the worker; it answers FAIL. While the inputs
        // are still going out, the connection is dropped instead (which stops it too).
        void Cancel();

    private:
        bool SendInputs(const std::vector<std::string>& inputs, std::string& error);

        Channel& m_channel;
        std::atomic<bool> m_cancel{false};
        // Held while the inputs go out, so CANCEL never lands inside a file's bytes.
        std::mutex m_sending;
        bool m_sent{false};
    };

    // What runs jobs on this computer, and what to tell the user about them.
    struct GenSettings
    {
        // Whether paired computers may run jobs here at all (`generate`).
        bool enabled{};
        // The worker (`gen-command`); empty: none is set up.
        std::string command;
        int timeoutSeconds{DefaultGenTimeoutSeconds};
        // Where job folders are made (~/.cache/gibson/gen).
        std::string folder;
        // A job started and ended (worker threads): who, its label, and how it went.
        std::function<void(const std::string& peer, const std::string& label)> started;
        std::function<void(const std::string& peer, const std::string& label, const std::string& outcome)> ended;
    };
}
