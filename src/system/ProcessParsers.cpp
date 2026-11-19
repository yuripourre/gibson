#include "ProcessParsers.h"

#include "Text.h"

#include <charconv>
#include <map>

namespace Gibson
{
    namespace
    {
        std::string FieldAfterComm(std::string_view stat, int want)
        {
            const size_t close = stat.rfind(')');
            if (close == std::string_view::npos)
            {
                return {};
            }
            std::string_view rest = stat.substr(close + 1);
            int field = 0;
            size_t at = 0;
            while (at < rest.size() && field <= want)
            {
                while (at < rest.size() && (rest[at] == ' ' || rest[at] == '\n'))
                {
                    ++at;
                }
                const size_t start = at;
                while (at < rest.size() && rest[at] != ' ' && rest[at] != '\n')
                {
                    ++at;
                }
                if (start == at)
                {
                    break;
                }
                if (field == want)
                {
                    return std::string(rest.substr(start, at - start));
                }
                ++field;
            }
            return {};
        }

        // In `/proc/pid/stat`, fields after the comm (which ends at the last ')').
        // tpgid is the 6th of those: state, ppid, pgrp, session, tty_nr, tpgid.
        constexpr int TpgidField = 5;

        std::string Trimmed(std::string_view text)
        {
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
            {
                text.remove_suffix(1);
            }
            return std::string(text);
        }

        // A login shell is the terminal sitting idle, not a program to picture.
        bool IsShell(std::string_view name)
        {
            for (const std::string_view shell : {"bash", "zsh", "fish", "sh", "dash", "ksh", "tcsh", "nu", "elvish", "xonsh"})
            {
                if (name == shell)
                {
                    return true;
                }
            }
            return false;
        }

        std::string Tpgid(std::string_view stat)
        {
            return FieldAfterComm(stat, TpgidField);
        }
    }

    std::string Ppid(std::string_view stat)
    {
        return FieldAfterComm(stat, 1);
    }

    std::string ForegroundCommand(const std::vector<ProcessStat>& processes)
    {
        std::string tpgid;
        for (const ProcessStat& process : processes)
        {
            const std::string id = Tpgid(process.stat);
            if (!id.empty() && id != "-1" && id != "0")
            {
                tpgid = id;
                break;
            }
        }
        if (tpgid.empty())
        {
            return {};
        }
        for (const ProcessStat& process : processes)
        {
            if (process.pid != tpgid)
            {
                continue;
            }
            const std::string name = ProcessName(process.comm, process.exe);
            return IsShell(name) ? std::string{} : name;
        }
        return {};
    }

    std::string AppImageDirIcon(std::string_view exe)
    {
        constexpr std::string_view Mount = "/.mount_";
        const size_t at = exe.find(Mount);
        if (at == std::string_view::npos)
        {
            return {};
        }
        const size_t slash = exe.find('/', at + Mount.size());
        if (slash == std::string_view::npos)
        {
            return {};
        }
        return std::string(exe.substr(0, slash)) + "/.DirIcon";
    }

    std::string UserName(std::string_view passwd, unsigned uid)
    {
        // name:password:uid:gid:...
        const std::string wanted = std::to_string(uid);
        for (const std::string& line : Lines(passwd))
        {
            const size_t first = line.find(':');
            const size_t second = first == std::string::npos ? std::string::npos : line.find(':', first + 1);
            const size_t third = second == std::string::npos ? std::string::npos : line.find(':', second + 1);
            if (third != std::string::npos && line.compare(second + 1, third - second - 1, wanted) == 0)
            {
                return line.substr(0, first);
            }
        }
        return {};
    }

    namespace
    {
        bool IsVersion(std::string_view name)
        {
            return !name.empty() && name.front() >= '0' && name.front() <= '9' && name.find_first_not_of("0123456789.") == std::string_view::npos;
        }
    }

    std::string ProcessName(std::string_view comm, std::string_view exe)
    {
        while (!comm.empty() && (comm.back() == '\n' || comm.back() == ' '))
        {
            comm.remove_suffix(1);
        }
        if (!IsVersion(comm))
        {
            return std::string(comm);
        }
        // From the end: past the versions, their folder and any bin.
        while (!exe.empty())
        {
            const size_t slash = exe.rfind('/');
            const std::string_view part = slash == std::string_view::npos ? exe : exe.substr(slash + 1);
            if (!part.empty() && !IsVersion(part) && part != "versions" && part != "bin")
            {
                return std::string(part);
            }
            exe = slash == std::string_view::npos ? std::string_view{} : exe.substr(0, slash);
        }
        return std::string(comm);
    }
}

namespace Gibson
{
    namespace
    {
        // In `/proc/pid/stat`, the process's start time (field 22) is the
        // 20th after the comm.
        constexpr int StartTimeField = 19;

        void SkipSpace(std::string_view text, size_t& at)
        {
            while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t'))
            {
                ++at;
            }
        }

        // The JSON string starting at `at` (on its quote), unescaped; `at`
        // ends past it. Nullopt when it does not end.
        std::optional<std::string> ReadString(std::string_view text, size_t& at)
        {
            std::string out;
            for (++at; at < text.size(); ++at)
            {
                const char c = text[at];
                if (c == '"')
                {
                    ++at;
                    return out;
                }
                if (c != '\\')
                {
                    out += c;
                    continue;
                }
                if (++at == text.size())
                {
                    return std::nullopt;
                }
                switch (text[at])
                {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':
                {
                    // Only what a path or a name needs: a code point below U+0800 or in the BMP.
                    unsigned code = 0;
                    if (at + 4 >= text.size() || std::from_chars(text.data() + at + 1, text.data() + at + 5, code, 16).ptr != text.data() + at + 5)
                    {
                        return std::nullopt;
                    }
                    at += 4;
                    if (code < 0x80)
                    {
                        out += static_cast<char>(code);
                    }
                    else if (code < 0x800)
                    {
                        out += static_cast<char>(0xc0 | (code >> 6));
                        out += static_cast<char>(0x80 | (code & 0x3f));
                    }
                    else
                    {
                        out += static_cast<char>(0xe0 | (code >> 12));
                        out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
                        out += static_cast<char>(0x80 | (code & 0x3f));
                    }
                    break;
                }
                default: out += text[at]; break;
                }
            }
            return std::nullopt;
        }

        // Past the value at `at`, whatever it is; false when the text ends inside it.
        bool SkipValue(std::string_view text, size_t& at)
        {
            if (at < text.size() && text[at] == '"')
            {
                return ReadString(text, at).has_value();
            }
            int depth = 0;
            while (at < text.size())
            {
                const char c = text[at];
                if (c == '"')
                {
                    if (!ReadString(text, at))
                    {
                        return false;
                    }
                    continue;
                }
                if (c == '[' || c == '{')
                {
                    ++depth;
                }
                else if (c == ']' || c == '}')
                {
                    if (depth == 0)
                    {
                        return true;
                    }
                    --depth;
                }
                else if (c == ',' && depth == 0)
                {
                    return true;
                }
                ++at;
            }
            return depth == 0;
        }

        // The top-level members of one JSON object: strings as they are,
        // anything else as its text (a number, true). Nullopt when `json` is not an object.
        std::optional<std::map<std::string, std::string>> TopLevelMembers(std::string_view json)
        {
            std::map<std::string, std::string> members;
            size_t at = 0;
            SkipSpace(json, at);
            if (at == json.size() || json[at] != '{')
            {
                return std::nullopt;
            }
            ++at;
            while (true)
            {
                SkipSpace(json, at);
                if (at < json.size() && json[at] == '}')
                {
                    return members;
                }
                if (at == json.size() || json[at] != '"')
                {
                    return std::nullopt;
                }
                const auto key = ReadString(json, at);
                SkipSpace(json, at);
                if (!key || at == json.size() || json[at] != ':')
                {
                    return std::nullopt;
                }
                ++at;
                SkipSpace(json, at);
                if (at < json.size() && json[at] == '"')
                {
                    const auto value = ReadString(json, at);
                    if (!value)
                    {
                        return std::nullopt;
                    }
                    members[*key] = *value;
                }
                else
                {
                    const size_t start = at;
                    if (!SkipValue(json, at))
                    {
                        return std::nullopt;
                    }
                    std::string_view raw = json.substr(start, at - start);
                    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\n' || raw.back() == '\r' || raw.back() == '\t'))
                    {
                        raw.remove_suffix(1);
                    }
                    members[*key] = std::string(raw);
                }
                SkipSpace(json, at);
                if (at < json.size() && json[at] == ',')
                {
                    ++at;
                }
                else if (at == json.size() || json[at] != '}')
                {
                    return std::nullopt;
                }
            }
        }
    }

    std::optional<ClaudeSession> ParseClaudeSession(std::string_view json, std::string_view stat)
    {
        const auto members = TopLevelMembers(json);
        if (!members)
        {
            return std::nullopt;
        }
        const auto field = [&](const char* key) {
            const auto found = members->find(key);
            return found == members->end() ? std::string{} : found->second;
        };
        const std::string pid = field("pid");
        const std::string status = field("status");
        const std::string start = FieldAfterComm(stat, StartTimeField);
        if (pid.empty() || status.empty() || start.empty() || field("procStart") != start)
        {
            return std::nullopt;
        }
        ClaudeSession session{pid, status, 0, field("cwd"), field("name")};
        const std::string changed = field("statusUpdatedAt");
        double ms = 0;
        if (std::from_chars(changed.data(), changed.data() + changed.size(), ms).ec == std::errc{})
        {
            session.statusChangedMs = static_cast<int64_t>(ms);
        }
        return session;
    }
}
