#include "ProcessParsers.h"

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
            const std::string name = Trimmed(process.comm);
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
}
