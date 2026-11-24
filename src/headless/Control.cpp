#include "Control.h"

#include "LocalApi.h"
#include "PairQueue.h"

#include <glib.h>

namespace Gibson
{
    namespace
    {
        constexpr const char* SocketFolder = "gibson";
        constexpr const char* SocketName = "headless.sock";
        constexpr const char* OkLine = "OK";
        constexpr std::string_view ErrPrefix = "ERR ";
        constexpr size_t MaxCodeDigits = 16;
        constexpr int AnswerTimeoutMs = 5000;
        constexpr size_t MaxAnswerBytes = 256 * 1024;
        constexpr size_t ReadBytes = 4096;

        std::string OneLine(const std::string& text)
        {
            const size_t end = text.find_first_of("\r\n");
            return end == std::string::npos ? text : text.substr(0, end);
        }
    }

    std::string EncodeControlRequest(const ControlRequest& request)
    {
        switch (request.verb)
        {
        case ControlVerb::Status:
            return "STATUS";
        case ControlVerb::Pending:
            return "PENDING";
        case ControlVerb::Accept:
            return "ACCEPT " + NormalizePairCode(request.code);
        case ControlVerb::Decline:
            return "DECLINE " + NormalizePairCode(request.code);
        }
        return "STATUS";
    }

    std::optional<ControlRequest> ParseControlRequest(std::string_view line)
    {
        if (line == "STATUS")
        {
            return ControlRequest{ControlVerb::Status, {}};
        }
        if (line == "PENDING")
        {
            return ControlRequest{ControlVerb::Pending, {}};
        }
        for (const auto& [prefix, verb] : {std::pair{std::string_view("ACCEPT "), ControlVerb::Accept}, {std::string_view("DECLINE "), ControlVerb::Decline}})
        {
            if (line.substr(0, prefix.size()) != prefix)
            {
                continue;
            }
            const std::string code(line.substr(prefix.size()));
            if (code.empty() || code.size() > MaxCodeDigits || NormalizePairCode(code) != code)
            {
                return std::nullopt;
            }
            return ControlRequest{verb, code};
        }
        return std::nullopt;
    }

    std::string EncodeControlAnswer(const ControlAnswer& answer)
    {
        std::string text = answer.ok ? std::string(OkLine) : std::string(ErrPrefix) + OneLine(answer.error);
        text += "\n";
        for (const std::string& line : answer.lines)
        {
            // An empty line would end the answer early.
            const std::string cut = OneLine(line);
            text += (cut.empty() ? std::string(" ") : cut) + "\n";
        }
        return text + "\n";
    }

    std::optional<ControlAnswer> ParseControlAnswer(std::string_view text)
    {
        const size_t end = text.find("\n\n");
        if (end == std::string_view::npos)
        {
            return std::nullopt;
        }
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= end)
        {
            const size_t newline = text.find('\n', start);
            lines.emplace_back(text.substr(start, newline - start));
            start = newline + 1;
        }
        ControlAnswer answer;
        if (lines.front() == OkLine)
        {
            answer.ok = true;
        }
        else if (lines.front().rfind(ErrPrefix, 0) == 0)
        {
            answer.error = lines.front().substr(ErrPrefix.size());
        }
        else
        {
            return std::nullopt;
        }
        answer.lines.assign(lines.begin() + 1, lines.end());
        return answer;
    }

    std::string ControlSocketPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_runtime_dir(), SocketFolder, SocketName, nullptr);
        return path;
    }

    bool AskControl(const std::string& path, const ControlRequest& request, ControlAnswer& answer, std::string& error)
    {
        const int fd = ConnectLocal(path);
        if (fd < 0)
        {
#ifdef __APPLE__
            error = "Headless Gibson is not running: nothing answers on " + path + ". (launchctl print gui/$(id -u)/io.github.yuripourre.gibson-headless)";
#else
            error = "Headless Gibson is not running: nothing answers on " + path + ". (systemctl --user status gibson-headless)";
#endif
            return false;
        }
        std::string text;
        std::optional<ControlAnswer> parsed;
        if (SendAllFd(fd, EncodeControlRequest(request) + "\n"))
        {
            char buffer[ReadBytes];
            while (!parsed && text.size() <= MaxAnswerBytes)
            {
                if (WaitLocal(fd, AnswerTimeoutMs) <= 0)
                {
                    break;
                }
                const int got = ReadLocal(fd, buffer, sizeof(buffer));
                if (got <= 0)
                {
                    break;
                }
                text.append(buffer, static_cast<size_t>(got));
                parsed = ParseControlAnswer(text);
            }
        }
        CloseLocal(fd);
        if (!parsed)
        {
            error = "Headless Gibson did not answer on " + path + ".";
            return false;
        }
        answer = std::move(*parsed);
        return true;
    }
}
