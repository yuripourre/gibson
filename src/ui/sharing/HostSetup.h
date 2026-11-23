#pragma once

// Adding a computer by address (Add Computer…), as plain functions: what was
// typed, the commands that set it up and ask it things over SSH, and what the
// installer (scripts/vps-install.sh --progress) says as it goes.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    constexpr uint16_t DefaultSshPort = 22;
    constexpr const char* DefaultGibsonAccount = "gibson";

    struct SshTarget
    {
        std::string user{"root"};
        std::string host;
        uint16_t port{DefaultSshPort};

        // user@host, with :port when it is not 22: what ssh and the installer take.
        std::string Text() const;
        bool operator==(const SshTarget&) const = default;
    };

    // "root@203.0.113.7", "203.0.113.7" (root), "ubuntu@vps.example.com:2222".
    // Nullopt for anything ssh would read as an option or a command.
    std::optional<SshTarget> ParseSshTarget(std::string_view text);
    // A plain Unix user name.
    bool ValidAccount(std::string_view name);

    struct InstallLine
    {
        enum class Kind
        {
            Step,
            Done,
            Failed,
            Other,
        };
        Kind kind{Kind::Other};
        int step{};
        int total{};
        // The step's text, or why it failed.
        std::string text;
        // Done: who the computer is.
        std::string fingerprint;
        std::string name;
    };
    InstallLine ParseInstallLine(std::string_view line);

    // The installer for `target`, run as Gibson's `account` there.
    std::vector<std::string> InstallerArgv(const std::string& script, const SshTarget& target, const std::string& account,
        const std::string& source, const std::string& log);
    // `remote` run as `account` on the target's host, never asking anything (keys only).
    std::vector<std::string> SshArgv(const SshTarget& target, const std::string& account, const std::string& remote);
    // What runs gibson-headless there with its socket found, also when the login set no runtime folder.
    std::string HeadlessCommand(const std::string& arguments);

    // The fingerprint in `gibson-headless status`, or empty.
    std::string FingerprintInStatus(std::string_view status);
}
