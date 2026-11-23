#include "HostSetup.h"

#include <glib.h>

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxHostBytes = 253;
        constexpr size_t MaxAccountBytes = 32;
        constexpr size_t FingerprintHexChars = 64;
        constexpr long MaxPort = 65535;

        bool HostCharacter(char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_';
        }

        bool Digits(std::string_view text)
        {
            return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
        }

        std::string_view Trimmed(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
            {
                text.remove_suffix(1);
            }
            return text;
        }

        // The number at the start of `text` and what follows it.
        bool TakeNumber(std::string_view& text, int& number)
        {
            size_t length = 0;
            while (length < text.size() && length < 4 && std::isdigit(static_cast<unsigned char>(text[length])))
            {
                ++length;
            }
            if (length == 0)
            {
                return false;
            }
            number = std::stoi(std::string(text.substr(0, length)));
            text.remove_prefix(length);
            return true;
        }
    }

    std::string SshTarget::Text() const
    {
        return user + "@" + host + (port == DefaultSshPort ? std::string() : ":" + std::to_string(port));
    }

    bool ValidAccount(std::string_view name)
    {
        if (name.empty() || name.size() > MaxAccountBytes || !(std::islower(static_cast<unsigned char>(name[0])) || name[0] == '_'))
        {
            return false;
        }
        return std::all_of(name.begin(), name.end(), [](char c) {
            return std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_' || c == '-';
        });
    }

    std::optional<SshTarget> ParseSshTarget(std::string_view typed)
    {
        std::string_view text = Trimmed(typed);
        SshTarget target;
        if (const size_t at = text.find('@'); at != std::string_view::npos)
        {
            const std::string_view user = text.substr(0, at);
            if (user.empty() || user.size() > MaxAccountBytes || user.front() == '-' ||
                !std::all_of(user.begin(), user.end(), [](char c) { return HostCharacter(c); }))
            {
                return std::nullopt;
            }
            target.user = std::string(user);
            text.remove_prefix(at + 1);
        }
        if (const size_t colon = text.rfind(':'); colon != std::string_view::npos)
        {
            const std::string_view port = text.substr(colon + 1);
            if (!Digits(port) || port.size() > 5 || std::stol(std::string(port)) < 1 || std::stol(std::string(port)) > MaxPort)
            {
                return std::nullopt;
            }
            target.port = static_cast<uint16_t>(std::stol(std::string(port)));
            text = text.substr(0, colon);
        }
        if (text.empty() || text.size() > MaxHostBytes || text.front() == '-' || !std::all_of(text.begin(), text.end(), HostCharacter))
        {
            return std::nullopt;
        }
        target.host = std::string(text);
        return target;
    }

    InstallLine ParseInstallLine(std::string_view line)
    {
        InstallLine parsed;
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        {
            line.remove_suffix(1);
        }
        if (line.rfind("STEP ", 0) == 0)
        {
            std::string_view rest = line.substr(5);
            int step = 0, total = 0;
            if (TakeNumber(rest, step) && !rest.empty() && rest.front() == '/' && (rest.remove_prefix(1), TakeNumber(rest, total)) &&
                step >= 1 && step <= total)
            {
                parsed.kind = InstallLine::Kind::Step;
                parsed.step = step;
                parsed.total = total;
                parsed.text = std::string(Trimmed(rest));
            }
            return parsed;
        }
        if (line.rfind("DONE ", 0) == 0)
        {
            const std::string_view rest = line.substr(5);
            const size_t space = rest.find(' ');
            const std::string_view fingerprint = rest.substr(0, space);
            if (fingerprint.size() == FingerprintHexChars && std::all_of(fingerprint.begin(), fingerprint.end(), [](char c) {
                    return std::isdigit(static_cast<unsigned char>(c)) || (c >= 'a' && c <= 'f');
                }))
            {
                parsed.kind = InstallLine::Kind::Done;
                parsed.fingerprint = std::string(fingerprint);
                parsed.name = space == std::string_view::npos ? std::string() : std::string(Trimmed(rest.substr(space)));
            }
            return parsed;
        }
        if (line.rfind("FAILED", 0) == 0)
        {
            parsed.kind = InstallLine::Kind::Failed;
            parsed.text = std::string(Trimmed(line.substr(6)));
            if (parsed.text.empty())
            {
                parsed.text = "The setup stopped.";
            }
        }
        return parsed;
    }

    std::vector<std::string> InstallerArgv(const std::string& script, const SshTarget& target, const std::string& account,
        const std::string& source, const std::string& log)
    {
        return {"bash", script, "--progress", "--user", account, "--source", source, "--log", log, target.Text()};
    }

    std::vector<std::string> SshArgv(const SshTarget& target, const std::string& account, const std::string& remote)
    {
        return {"ssh", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes", "-o", "ConnectTimeout=20", "-p",
            std::to_string(target.port), "--", account + "@" + target.host, remote};
    }

    std::string HeadlessCommand(const std::string& arguments)
    {
        return "XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/$(id -u)} ~/.local/bin/gibson-headless " + arguments;
    }

    std::string FingerprintInStatus(std::string_view status)
    {
        constexpr std::string_view Label = "fingerprint: ";
        size_t start = 0;
        while (start < status.size())
        {
            const size_t end = status.find('\n', start);
            const std::string_view line = Trimmed(status.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
            if (line.rfind(Label, 0) == 0)
            {
                const std::string_view fingerprint = line.substr(Label.size());
                if (fingerprint.size() == FingerprintHexChars)
                {
                    return std::string(fingerprint);
                }
            }
            if (end == std::string_view::npos)
            {
                break;
            }
            start = end + 1;
        }
        return {};
    }

    std::vector<std::string> PasswordAccounts(const SshTarget& target)
    {
        if (target.user != "root")
        {
            return {target.user};
        }
        return {"root", "ubuntu", "debian"};
    }

    std::string PublicKeyOf(std::string_view line)
    {
        line = Trimmed(line);
        const size_t space = line.find(' ');
        if (space == std::string_view::npos)
        {
            return {};
        }
        const std::string_view type = line.substr(0, space);
        std::string_view rest = line.substr(space + 1);
        const std::string_view base64 = rest.substr(0, rest.find(' '));
        const bool knownType = type == "ssh-ed25519" || type == "ssh-rsa" || type.rfind("ecdsa-sha2-", 0) == 0 ||
                               type.rfind("sk-", 0) == 0;
        const bool plain = !base64.empty() && std::all_of(base64.begin(), base64.end(), [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '/' || c == '=';
        });
        if (!knownType || !plain || !std::all_of(type.begin(), type.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '@' || c == '.'; }))
        {
            return {};
        }
        return std::string(type) + " " + std::string(base64);
    }

    std::string KeyInstallScript(const std::string& publicKey)
    {
        // POSIX sh: the account's shell may not be bash. `f` holds no single quote,
        // and the key is checked (PublicKeyOf): letters, digits and + / = - @ . only.
        const std::string add = "mkdir -p \"$1/.ssh\" && chmod 700 \"$1/.ssh\" && touch \"$1/.ssh/authorized_keys\" && "
                                "{ grep -qxF \"$2\" \"$1/.ssh/authorized_keys\" || printf \"%s\\n\" \"$2\" >> \"$1/.ssh/authorized_keys\"; } && "
                                "chmod 600 \"$1/.ssh/authorized_keys\"";
        return "IFS= read -r pw; key='" + publicKey + "'; f='" + add + "'; "
               "sh -c \"$f\" add \"$HOME\" \"$key\" && echo KEY-OK; "
               "if [ \"$(id -u)\" = 0 ]; then echo ROOT-KEY-OK; "
               "elif printf '%s\\n' \"$pw\" | sudo -S -p '' sh -c \"$f\" add /root \"$key\" 2>/dev/null; then echo ROOT-KEY-OK; fi";
    }

    std::vector<std::string> PasswordSshArgv(const SshTarget& target, const std::string& account, const std::string& remote)
    {
        return {"ssh", "-o", "PreferredAuthentications=password,keyboard-interactive", "-o", "PubkeyAuthentication=no", "-o",
            "NumberOfPasswordPrompts=1", "-o", "StrictHostKeyChecking=yes", "-o", "ConnectTimeout=20", "-p", std::to_string(target.port),
            "--", account + "@" + target.host, remote};
    }

    std::string KnownHostName(const SshTarget& target)
    {
        return target.port == DefaultSshPort ? target.host : "[" + target.host + "]:" + std::to_string(target.port);
    }

    std::vector<std::string> KnownHostArgv(const SshTarget& target)
    {
        return {"ssh-keygen", "-F", KnownHostName(target)};
    }

    std::vector<std::string> KeyscanArgv(const SshTarget& target)
    {
        return {"ssh-keyscan", "-T", "10", "-p", std::to_string(target.port), "--", target.host};
    }

    std::vector<HostKey> ParseKeyscan(std::string_view output)
    {
        std::vector<HostKey> keys;
        size_t start = 0;
        while (start < output.size())
        {
            size_t end = output.find('\n', start);
            if (end == std::string_view::npos)
            {
                end = output.size();
            }
            std::string line(output.substr(start, end - start));
            start = end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            {
                line.pop_back();
            }
            if (line.empty() || line[0] == '#')
            {
                continue;
            }
            g_auto(GStrv) parts = g_strsplit(line.c_str(), " ", 0);
            if (g_strv_length(parts) != 3)
            {
                continue;
            }
            const char* type = parts[1];
            if (!g_str_has_prefix(type, "ssh-") && !g_str_has_prefix(type, "ecdsa-") && !g_str_has_prefix(type, "sk-"))
            {
                continue;
            }
            gsize size = 0;
            g_autofree guchar* blob = g_base64_decode(parts[2], &size);
            if (blob == nullptr || size == 0)
            {
                continue;
            }
            guint8 digest[32];
            gsize digestSize = sizeof digest;
            GChecksum* checksum = g_checksum_new(G_CHECKSUM_SHA256);
            g_checksum_update(checksum, blob, size);
            g_checksum_get_digest(checksum, digest, &digestSize);
            g_checksum_free(checksum);
            g_autofree gchar* encoded = g_base64_encode(digest, digestSize);
            std::string fingerprint = std::string("SHA256:") + encoded;
            while (fingerprint.ends_with('='))
            {
                fingerprint.pop_back();
            }
            keys.push_back({parts[1], fingerprint, line});
        }
        return keys;
    }
}
