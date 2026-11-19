#include "ProcessParsers.h"

#include "Text.h"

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
