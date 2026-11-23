#include "CommandLaunch.h"

#include "Text.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        std::string Quote(const std::string& text)
        {
            g_autofree char* quoted = g_shell_quote(text.c_str());
            return quoted;
        }
    }

    std::string CgroupBase(std::string_view selfCgroup, unsigned uid)
    {
        const size_t path = selfCgroup.find("0::");
        if (path != std::string_view::npos)
        {
            const size_t end = selfCgroup.find('\n', path);
            const std::string_view line = selfCgroup.substr(path + 3, end == std::string_view::npos ? end : end - path - 3);
            const size_t user = line.find("/user@");
            const size_t service = user == std::string_view::npos ? user : line.find(".service", user);
            if (service != std::string_view::npos)
            {
                return "/sys/fs/cgroup" + std::string(line.substr(0, service + 8)) + "/app.slice/";
            }
        }
        return "/sys/fs/cgroup/user.slice/user-" + std::to_string(uid) + ".slice/user@" + std::to_string(uid) + ".service/app.slice/";
    }

    std::string ChooseShell(const char* shell)
    {
#ifdef _WIN32
        (void)shell;
        return "powershell.exe";
#else
        g_autofree char* base = shell ? g_path_get_basename(shell) : nullptr;
        if (base && (g_str_equal(base, "bash") || g_str_equal(base, "zsh")))
        {
            return shell;
        }
        return "/bin/bash";
#endif
    }

    std::string CommandScript(const std::string& directory, const std::string& command, const std::string& exitPath,
        const std::string& name)
    {
#ifdef _WIN32
        auto quote = [](const std::string& text) {
            std::string out;
            for (const char c : text)
            {
                out += c == '\'' ? "''" : std::string(1, c);
            }
            return "'" + out + "'";
        };
        const std::string pidPath = exitPath.size() > 5 && exitPath.ends_with(".exit") ? exitPath.substr(0, exitPath.size() - 5) + ".pid" : exitPath + ".pid";
        return "Set-Location -LiteralPath " + quote(directory) + "\n" +
            "Set-Content -LiteralPath " + quote(pidPath) + " -Value $PID\n" +
            "$code = 0\n" +
            "try { & ([scriptblock]::Create(" + quote(command) + ")); if ($LASTEXITCODE -ne $null) { $code = $LASTEXITCODE } } catch { $code = 1; Write-Error $_ }\n" +
            "Set-Content -LiteralPath " + quote(exitPath) + " -Value \"$code`n\" -NoNewline\n" +
            "Write-Host \"`n[" + name + " exited with $code. Press Enter to close.]\"\n" +
            "Read-Host | Out-Null\n";
#else
        // Keep the window open after the command ends, so its output can be read.
        return "cd " + Quote(directory) + " 2>/dev/null; " + command + "\n" + "status=$?; echo $status > " + Quote(exitPath) + "; " +
            "printf '\\n\\033[2m[%s exited with %d. Press Enter to close.]\\033[0m' " + Quote(name) + " $status; read -r _";
#endif
    }

    std::optional<std::vector<std::string>> LaunchArgv(const std::string& terminal, const std::string& unit, const std::string& shell,
        const std::string& script, std::string& error, bool inTmux)
    {
        gint argc = 0;
        g_auto(GStrv) prefix = nullptr;
        g_autoptr(GError) parseError = nullptr;
        if (!g_shell_parse_argv(terminal.c_str(), &argc, &prefix, &parseError))
        {
            error = parseError->message;
            return std::nullopt;
        }
        std::vector<std::string> argv(prefix, prefix + argc);
#ifdef _WIN32
        (void)unit;
        (void)shell;
        (void)inTmux;
        argv.push_back("powershell.exe");
        argv.push_back("-NoProfile");
        argv.push_back("-Command");
        argv.push_back(script);
#else
        if (inTmux)
        {
            for (const std::string& arg : {std::string("tmux"), std::string("-L"), std::string(TmuxSocket), std::string("new-session"),
                     std::string("-A"), std::string("-s"), unit})
            {
                argv.push_back(arg);
            }
        }
        for (const std::string& arg : {std::string("systemd-run"), std::string("--user"), std::string("--scope"), std::string("--quiet"),
                 std::string("--collect"), "--unit=" + unit, std::string("--"), shell, std::string("-ic"), script})
        {
            argv.push_back(arg);
        }
#endif
        return argv;
    }

    std::optional<std::vector<std::string>> ReattachArgv(const std::string& terminal, const std::string& unit, std::string& error)
    {
        gint argc = 0;
        g_auto(GStrv) prefix = nullptr;
        g_autoptr(GError) parseError = nullptr;
        if (!g_shell_parse_argv(terminal.c_str(), &argc, &prefix, &parseError))
        {
            error = parseError->message;
            return std::nullopt;
        }
        std::vector<std::string> argv(prefix, prefix + argc);
        for (const std::string& arg : {std::string("tmux"), std::string("-L"), std::string(TmuxSocket), std::string("attach-session"),
                 std::string("-t"), "=" + unit})
        {
            argv.push_back(arg);
        }
        return argv;
    }

    std::optional<int> ParseExitCode(std::string_view text)
    {
        if (text.empty() || text.back() != '\n')
        {
            return std::nullopt;
        }
        return static_cast<int>(ToNumber(text));
    }

    std::optional<uint64_t> SocketInode(std::string_view linkTarget)
    {
        constexpr std::string_view prefix = "socket:[";
        if (linkTarget.substr(0, prefix.size()) != prefix)
        {
            return std::nullopt;
        }
        return ToNumber(linkTarget.substr(prefix.size()));
    }

    double CpuPercent(uint64_t usage, uint64_t lastUsage, int64_t now, int64_t lastTime)
    {
        return now > lastTime ? 100.0 * static_cast<double>(usage - lastUsage) / static_cast<double>(now - lastTime) : 0;
    }
}
