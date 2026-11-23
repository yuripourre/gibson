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
    // `remote` run as `account` on the target's host, never asking anything (keys only),
    // and only with the host key known_hosts has for it (CheckHostKey puts it there).
    std::vector<std::string> SshArgv(const SshTarget& target, const std::string& account, const std::string& remote);
    // What runs gibson-headless there with its socket found, also when the login set no runtime folder.
    std::string HeadlessCommand(const std::string& arguments);

    // The fingerprint in `gibson-headless status`, or empty.
    std::string FingerprintInStatus(std::string_view status);

    // With a password (Add Computer…'s, used once to put this computer's SSH key there):
    //
    // The accounts to try it on: the one typed, and for root the users cloud images
    // log in as instead (a provider may give "root pass" for an ubuntu account).
    std::vector<std::string> PasswordAccounts(const SshTarget& target);
    // An OpenSSH public key line ("ssh-ed25519 AAAA… comment") as "type base64",
    // or empty when it is not one (nothing else may reach the remote script).
    std::string PublicKeyOf(std::string_view line);
    // The script run there with the password on its standard input: it adds `publicKey`
    // to the account's authorized_keys, and to root's through sudo (given the password
    // when it asks). It prints KEY-OK, then ROOT-KEY-OK when root has it too.
    std::string KeyInstallScript(const std::string& publicKey);
    // ssh that logs in with the password only, which `askpass` hands over (SSH_ASKPASS).
    std::vector<std::string> PasswordSshArgv(const SshTarget& target, const std::string& account, const std::string& remote);

    // The host as known_hosts names it: "host", or "[host]:port" off port 22.
    std::string KnownHostName(const SshTarget& target);
    // `ssh-keygen -F`: succeeds when known_hosts has a key for the host already.
    std::vector<std::string> KnownHostArgv(const SshTarget& target);
    // `ssh-keyscan`: the host keys it shows, as known_hosts lines.
    std::vector<std::string> KeyscanArgv(const SshTarget& target);

    // One key the host showed, before anything is sent to it: its type, its SHA-256
    // fingerprint as ssh prints it ("SHA256:..."), and the known_hosts line.
    struct HostKey
    {
        std::string type;
        std::string fingerprint;
        std::string line;
    };
    // The keys in ssh-keyscan's output (comment lines and anything malformed skipped).
    std::vector<HostKey> ParseKeyscan(std::string_view output);
}
