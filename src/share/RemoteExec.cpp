#include "RemoteExec.h"

#include "Names.h"
#include "SharedCommands.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr const char* HexDigits = "0123456789abcdef";
        constexpr int HexBase = 16;
        constexpr int DecimalBase = 10;
        constexpr int NibbleBits = 4;
        constexpr size_t RequestFields = 6;
        constexpr size_t PipeRequestFields = 4;
        constexpr size_t SizeFields = 3;
        constexpr size_t CommandFields = 4;
        constexpr size_t MaxCommandIdChars = 16;

        int HexValue(char c)
        {
            if (c >= '0' && c <= '9')
            {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f')
            {
                return c - 'a' + 10;
            }
            return -1;
        }

        // A whole number, nothing else; nullopt otherwise.
        std::optional<long> WholeNumber(const std::string& text)
        {
            if (text.empty() || text.size() > 10)
            {
                return std::nullopt;
            }
            char* end = nullptr;
            const long value = std::strtol(text.c_str(), &end, DecimalBase);
            if (*end != '\0')
            {
                return std::nullopt;
            }
            return value;
        }

        // The length announced by a "<VERB> <len>" frame, within the chunk limit.
        std::optional<size_t> ChunkLength(const Fields& fields)
        {
            if (fields.size() != 2)
            {
                return std::nullopt;
            }
            const std::optional<long> length = WholeNumber(fields[1]);
            if (!length || *length < 0 || static_cast<size_t>(*length) > MaxExecChunkBytes)
            {
                return std::nullopt;
            }
            return static_cast<size_t>(*length);
        }

        bool WriteChunk(Channel& channel, const char* verb, const std::string& data)
        {
            // One write, so the header and its bytes never have another frame between them.
            const std::string whole = EncodeFrame({verb, std::to_string(data.size())}) + data;
            return channel.WriteAll(whole.data(), whole.size());
        }

        bool ReadChunk(Channel& channel, const Fields& fields, std::string& data)
        {
            const std::optional<size_t> length = ChunkLength(fields);
            if (!length)
            {
                return false;
            }
            data.assign(*length, '\0');
            return *length == 0 || channel.ReadExactly(data.data(), *length);
        }
    }

    std::string HexEncode(std::string_view bytes)
    {
        std::string out;
        out.reserve(bytes.size() * 2);
        for (const char c : bytes)
        {
            const unsigned char byte = static_cast<unsigned char>(c);
            out += HexDigits[byte >> NibbleBits];
            out += HexDigits[byte & (HexBase - 1)];
        }
        return out;
    }

    std::optional<std::string> HexDecode(std::string_view text)
    {
        if (text.size() % 2 != 0)
        {
            return std::nullopt;
        }
        std::string out;
        out.reserve(text.size() / 2);
        for (size_t i = 0; i < text.size(); i += 2)
        {
            const int high = HexValue(text[i]);
            const int low = HexValue(text[i + 1]);
            if (high < 0 || low < 0)
            {
                return std::nullopt;
            }
            out += static_cast<char>((high << NibbleBits) | low);
        }
        return out;
    }

    TerminalSize ClampSize(long cols, long rows)
    {
        TerminalSize size;
        size.cols = static_cast<int>(std::clamp<long>(cols, MinTerminalSize, MaxTerminalCols));
        size.rows = static_cast<int>(std::clamp<long>(rows, MinTerminalSize, MaxTerminalRows));
        return size;
    }

    Fields EncodeExecRequest(const ExecRequest& request)
    {
        if (request.pipes)
        {
            return {"EXECPIPE", SanitizeText(request.name, MaxExecNameBytes), HexEncode(request.command), HexEncode(request.cwd)};
        }
        const TerminalSize size = ClampSize(request.cols, request.rows);
        return {"EXEC", SanitizeText(request.name, MaxExecNameBytes), HexEncode(request.command), HexEncode(request.cwd),
            std::to_string(size.cols), std::to_string(size.rows)};
    }

    std::optional<ExecRequest> ParseExecRequest(const Fields& fields)
    {
        const bool pipes = fields.size() == PipeRequestFields && !fields.empty() && fields[0] == "EXECPIPE";
        if (!pipes && (fields.size() != RequestFields || fields[0] != "EXEC"))
        {
            return std::nullopt;
        }
        const std::optional<std::string> command = HexDecode(fields[2]);
        const std::optional<std::string> cwd = HexDecode(fields[3]);
        const std::optional<long> cols = pipes ? std::optional<long>(DefaultTerminalCols) : WholeNumber(fields[4]);
        const std::optional<long> rows = pipes ? std::optional<long>(DefaultTerminalRows) : WholeNumber(fields[5]);
        if (!command || !cwd || !cols || !rows || command->size() > MaxExecCommandBytes || cwd->size() > MaxNameBytes * 16 ||
            command->find('\0') != std::string::npos || cwd->find('\0') != std::string::npos)
        {
            return std::nullopt;
        }
        ExecRequest request;
        request.name = SanitizeText(fields[1], MaxExecNameBytes);
        request.command = *command;
        request.cwd = *cwd;
        const TerminalSize size = ClampSize(*cols, *rows);
        request.cols = size.cols;
        request.rows = size.rows;
        request.pipes = pipes;
        return request;
    }

    std::string RemoteScript(const std::string& cwd, const std::string& command, const std::string& shell, const std::string& home)
    {
        std::string directory = cwd.empty() ? home : cwd;
        if (directory == "~")
        {
            directory = home;
        }
        else if (directory.rfind("~/", 0) == 0)
        {
            directory = home + directory.substr(1);
        }
        auto quote = [](const std::string& text) {
            g_autofree char* quoted = g_shell_quote(text.c_str());
            return std::string(quoted);
        };
        const std::string body = command.empty() ? "exec " + quote(shell) + " -i" : command;
        return "cd " + quote(directory) + " 2>/dev/null; " + body + "\n";
    }

    std::vector<std::string> RemoteArgv(const std::string& shell, const std::string& script, const std::string& unit, bool useScope, bool interactive)
    {
        std::vector<std::string> argv;
        if (useScope)
        {
            for (const char* part : {"systemd-run", "--user", "--scope", "--quiet", "--collect"})
            {
                argv.push_back(part);
            }
            argv.push_back("--unit=" + unit);
            argv.push_back("--");
        }
        argv.push_back(shell);
        if (interactive)
        {
            argv.push_back("-ic");
        }
        else
        {
            // A login shell: the user's environment (PATH), but no terminal to want.
            argv.push_back("-l");
            argv.push_back("-c");
        }
        argv.push_back(script);
        return argv;
    }

    bool ValidCommandId(const std::string& id)
    {
        return !id.empty() && id.size() <= MaxCommandIdChars &&
               std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_'; });
    }

    Fields EncodeCommandList(const std::vector<PeerCommand>& commands)
    {
        Fields reply{"OK"};
        size_t count = 0;
        for (const PeerCommand& command : commands)
        {
            if (count >= MaxSharedCommands)
            {
                break;
            }
            if (!ValidCommandId(command.id) || command.command.empty() || command.command.size() > MaxSharedCommandBytes ||
                command.cwd.size() > MaxSharedCommandBytes)
            {
                continue;
            }
            reply.push_back(command.id);
            reply.push_back(SanitizeText(command.name, MaxExecNameBytes));
            reply.push_back(HexEncode(command.command));
            reply.push_back(HexEncode(command.cwd));
            ++count;
        }
        return reply;
    }

    std::vector<PeerCommand> ParseCommandList(const Fields& reply)
    {
        std::vector<PeerCommand> commands;
        for (size_t i = 1; i + CommandFields <= reply.size() && commands.size() < MaxSharedCommands; i += CommandFields)
        {
            const std::optional<std::string> command = HexDecode(reply[i + 2]);
            const std::optional<std::string> cwd = HexDecode(reply[i + 3]);
            if (!ValidCommandId(reply[i]) || !command || !cwd || command->empty() || command->size() > MaxSharedCommandBytes ||
                cwd->size() > MaxSharedCommandBytes || command->find('\0') != std::string::npos || cwd->find('\0') != std::string::npos)
            {
                continue;
            }
            commands.push_back({reply[i], SanitizeText(reply[i + 1], MaxExecNameBytes), *command, *cwd});
        }
        return commands;
    }

    bool ReadExecInput(Channel& channel, ExecInput& input)
    {
        Fields fields;
        if (!channel.ReadFrame(fields) || fields.empty())
        {
            return false;
        }
        if (fields[0] == "IN")
        {
            input.kind = ExecInput::Kind::Data;
            return ReadChunk(channel, fields, input.data);
        }
        if (fields[0] == "SIZE" && fields.size() == SizeFields)
        {
            const std::optional<long> cols = WholeNumber(fields[1]);
            const std::optional<long> rows = WholeNumber(fields[2]);
            if (!cols || !rows)
            {
                return false;
            }
            input.kind = ExecInput::Kind::Size;
            input.size = ClampSize(*cols, *rows);
            return true;
        }
        if (fields[0] == "HUP")
        {
            input.kind = ExecInput::Kind::Hangup;
            return true;
        }
        if (fields[0] == "EOF")
        {
            input.kind = ExecInput::Kind::EndOfInput;
            return true;
        }
        return false;
    }

    bool ReadExecOutput(Channel& channel, ExecOutput& output)
    {
        Fields fields;
        if (!channel.ReadFrame(fields) || fields.empty())
        {
            return false;
        }
        if (fields[0] == "OUT")
        {
            output.kind = ExecOutput::Kind::Data;
            return ReadChunk(channel, fields, output.data);
        }
        if (fields[0] == "ERROUT")
        {
            output.kind = ExecOutput::Kind::ErrorData;
            return ReadChunk(channel, fields, output.data);
        }
        if (fields[0] == "EXIT" && fields.size() == 2)
        {
            const std::optional<long> code = WholeNumber(fields[1]);
            if (!code)
            {
                return false;
            }
            output.kind = ExecOutput::Kind::Exit;
            output.exitCode = static_cast<int>(*code);
            return true;
        }
        return false;
    }

    bool WriteExecInput(Channel& channel, const ExecInput& input)
    {
        switch (input.kind)
        {
        case ExecInput::Kind::Data:
            return WriteChunk(channel, "IN", input.data);
        case ExecInput::Kind::Size:
            return channel.WriteFrame({"SIZE", std::to_string(input.size.cols), std::to_string(input.size.rows)});
        case ExecInput::Kind::Hangup:
            return channel.WriteFrame({"HUP"});
        case ExecInput::Kind::EndOfInput:
            return channel.WriteFrame({"EOF"});
        }
        return false;
    }

    bool WriteExecOutput(Channel& channel, const ExecOutput& output)
    {
        if (output.kind == ExecOutput::Kind::Data)
        {
            return WriteChunk(channel, "OUT", output.data);
        }
        if (output.kind == ExecOutput::Kind::ErrorData)
        {
            return WriteChunk(channel, "ERROUT", output.data);
        }
        return channel.WriteFrame({"EXIT", std::to_string(output.exitCode)});
    }
}
