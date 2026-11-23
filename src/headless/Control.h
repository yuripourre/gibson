#pragma once

// How `gibson-headless <command>` talks to the running headless Gibson: one
// line on a unix socket only this user can open
// ($XDG_RUNTIME_DIR/gibson/headless.sock), and the answer back.
//
//   STATUS            who this computer is, what it allows, and who it is paired with
//   PENDING           the pairing requests waiting for an answer
//   ACCEPT <code>     pairs with the computer that shows <code>
//   DECLINE <code>    turns it down
//
// The answer is "OK" or "ERR <why>" on its first line, then lines of text for
// a person, then an empty line.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    enum class ControlVerb
    {
        Status,
        Pending,
        Accept,
        Decline,
    };

    struct ControlRequest
    {
        ControlVerb verb{ControlVerb::Status};
        // ACCEPT and DECLINE: the code as typed (digits only travel).
        std::string code;

        bool operator==(const ControlRequest&) const = default;
    };

    struct ControlAnswer
    {
        bool ok{};
        // ERR's reason.
        std::string error;
        std::vector<std::string> lines;

        bool operator==(const ControlAnswer&) const = default;
    };

    // The request line, without its newline.
    std::string EncodeControlRequest(const ControlRequest& request);
    std::optional<ControlRequest> ParseControlRequest(std::string_view line);

    // The answer, ending with its empty line; a line never holds a newline (each is cut there).
    std::string EncodeControlAnswer(const ControlAnswer& answer);
    // Nullopt until the empty line has come, or when it is not an answer.
    std::optional<ControlAnswer> ParseControlAnswer(std::string_view text);

    // $XDG_RUNTIME_DIR/gibson/headless.sock.
    std::string ControlSocketPath();

    // Client side: asks the running headless Gibson. False (and `error`) when it cannot be asked.
    bool AskControl(const std::string& path, const ControlRequest& request, ControlAnswer& answer, std::string& error);
}
