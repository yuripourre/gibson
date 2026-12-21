#include "Generation.h"

#include "Format.h"
#include "LocalApi.h"
#include "Names.h"
#include "Peer.h"
#include "RemoteExec.h"
#include "WinQuote.h"

#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include "WinPort.h"
#include "ExePath.h"
#else
#include <ftw.h>
#include "PosixPort.h"
#include <unistd.h>
#endif

#include <glib.h>
#include <glib/gstdio.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <variant>

namespace Gibson
{
    namespace
    {
        constexpr int DecimalBase = 10;
        constexpr size_t MaxNumberChars = 20;
        constexpr size_t RequestFields = 4;
        // With <needs>, and with <needs> and <requires>.
        constexpr size_t RequestFieldsWithNeeds = 5;
        constexpr size_t RequestFieldsWithRequires = 6;
        // <needs> when the job names none but requires something.
        constexpr const char* NoNeeds = "-";
        constexpr int FileMode = 0600;
        // Open folders nftw may hold while it walks a job folder.
        constexpr int WalkFolders = 16;
        constexpr const char* PartialSuffix = ".partial";
        constexpr const char* Lost = "The connection was lost.";
        constexpr const char* Cancelled = "Cancelled.";
        const std::string InputsTooBig = "The inputs are too big (" + std::to_string(MaxGenInputBytes >> 30) + " GB at most).";

        // A whole non-negative number, nothing else; nullopt otherwise.
        std::optional<uint64_t> WholeNumber(const std::string& text)
        {
            if (text.empty() || text.size() > MaxNumberChars || !std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }))
            {
                return std::nullopt;
            }
            errno = 0;
            const unsigned long long value = std::strtoull(text.c_str(), nullptr, DecimalBase);
            if (errno == ERANGE)
            {
                return std::nullopt;
            }
            return static_cast<uint64_t>(value);
        }

        int RemoveEntry(const char* path, const struct stat*, int, struct FTW*)
        {
            remove(path);
            return 0;
        }

        std::string Quote(const std::string& text)
        {
            g_autofree char* quoted = g_shell_quote(text.c_str());
            return quoted;
        }

        bool WriteAllFd(int fd, const char* data, size_t length)
        {
            while (length > 0)
            {
                const ssize_t put = write(fd, data, length);
                if (put < 0 && errno == EINTR)
                {
                    continue;
                }
                if (put <= 0)
                {
                    return false;
                }
                data += put;
                length -= static_cast<size_t>(put);
            }
            return true;
        }

        // Writes the FILE frame and the bytes, stopping between chunks when `stop` is set.
        bool SendFd(Channel& channel, int fd, const std::string& name, uint64_t size, const std::atomic<bool>* stop)
        {
            GenFrame header;
            header.kind = GenFrame::Kind::File;
            header.text = name;
            header.size = size;
            if (!channel.WriteFrame(EncodeGenFrame(header)))
            {
                return false;
            }
            std::vector<char> buffer(ChunkBytes);
            uint64_t left = size;
            while (left > 0)
            {
                if (stop && *stop)
                {
                    return false;
                }
                const ssize_t got = read(fd, buffer.data(), static_cast<size_t>(std::min<uint64_t>(left, buffer.size())));
                if (got <= 0)
                {
                    // The file shrank: the promised length cannot be kept.
                    return false;
                }
                if (!channel.WriteAll(buffer.data(), static_cast<size_t>(got)))
                {
                    return false;
                }
                left -= static_cast<uint64_t>(got);
            }
            return true;
        }

        // A regular file opened for reading without following links, and its size; -1 otherwise.
        int OpenPlain(const std::string& path, uint64_t& size)
        {
            const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
            struct stat info{};
            if (fd >= 0 && (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)))
            {
                close(fd);
                return -1;
            }
            size = fd >= 0 ? static_cast<uint64_t>(info.st_size) : 0;
            return fd;
        }
    }

    bool ValidGenName(std::string_view name)
    {
        return ValidFileName(name);
    }

    bool ValidGenOutputName(std::string_view name)
    {
        if (name.empty() || name.size() > MaxGenOutputNameBytes || !ValidRelativePath(name))
        {
            return false;
        }
        return std::count(name.begin(), name.end(), '/') < MaxGenOutputDepth;
    }

    namespace
    {
        Fields EncodeRequestAs(const char* verb, const GenRequest& request)
        {
            Fields fields{verb, HexEncode(SanitizeText(request.label, MaxGenLabelBytes)), HexEncode(request.spec), std::to_string(request.inputs)};
            // Only when it names some, so a request without is one an older Gibson knows.
            const std::string needs = JoinGenNeeds(request.needs);
            const std::string required = JoinGenNeeds(request.required);
            if (!needs.empty() || !required.empty())
            {
                fields.push_back(needs.empty() ? NoNeeds : needs);
            }
            if (!required.empty())
            {
                fields.push_back(required);
            }
            return fields;
        }

        std::optional<GenRequest> ParseRequestAs(const char* verb, const Fields& fields, std::string& error)
        {
            error = "bad request";
            if ((fields.size() != RequestFields && fields.size() != RequestFieldsWithNeeds && fields.size() != RequestFieldsWithRequires) ||
                fields[0] != verb)
            {
                return std::nullopt;
            }
            std::vector<std::string> needs;
            if (fields.size() >= RequestFieldsWithNeeds && !(fields.size() == RequestFieldsWithRequires && fields[4] == NoNeeds))
            {
                const std::optional<std::vector<std::string>> named = ParseGenNeeds(fields[4]);
                if (!named || named->empty())
                {
                    error = "The job's needs are not resource names.";
                    return std::nullopt;
                }
                needs = *named;
            }
            std::vector<std::string> required;
            if (fields.size() == RequestFieldsWithRequires)
            {
                const std::optional<std::vector<std::string>> named = ParseGenNeeds(fields[5]);
                if (!named || named->empty() || named->size() > MaxGenRequires)
                {
                    error = "The job's requirements are not capability names.";
                    return std::nullopt;
                }
                required = *named;
            }
            const std::optional<std::string> label = HexDecode(fields[1]);
            const std::optional<std::string> spec = HexDecode(fields[2]);
            const std::optional<uint64_t> inputs = WholeNumber(fields[3]);
            if (!label || !spec || !inputs || spec->empty())
            {
                return std::nullopt;
            }
            if (spec->size() > MaxGenSpecBytes)
            {
                error = "The spec is too big.";
                return std::nullopt;
            }
            if (*inputs > static_cast<uint64_t>(MaxGenFiles))
            {
                error = "Too many input files.";
                return std::nullopt;
            }
            error.clear();
            GenRequest request;
            request.label = SanitizeText(*label, MaxGenLabelBytes);
            request.spec = *spec;
            request.inputs = static_cast<int>(*inputs);
            request.needs = std::move(needs);
            request.required = std::move(required);
            return request;
        }
    }

    Fields EncodeGenRequest(const GenRequest& request)
    {
        return EncodeRequestAs("GEN", request);
    }

    std::optional<GenRequest> ParseGenRequest(const Fields& fields, std::string& error)
    {
        return ParseRequestAs("GEN", fields, error);
    }

    Fields EncodeGenStartRequest(const GenRequest& request)
    {
        return EncodeRequestAs("GENSTART", request);
    }

    std::optional<GenRequest> ParseGenStartRequest(const Fields& fields, std::string& error)
    {
        return ParseRequestAs("GENSTART", fields, error);
    }


    Fields EncodeGenCapsReply(const std::string& caps)
    {
        return {"OK", HexEncode(caps)};
    }

    std::string GenCapsWithSlots(const std::string& caps, const std::string& slotsJson)
    {
        const size_t open = caps.find_first_not_of(" \t\r\n");
        const size_t close = caps.find_last_not_of(" \t\r\n");
        if (slotsJson.empty() || open == std::string::npos || caps[open] != '{' || caps[close] != '}')
        {
            return caps;
        }
        const bool empty = caps.find_first_not_of(" \t\r\n", open + 1) == close;
        std::string out = caps.substr(0, close);
        while (!out.empty() && g_ascii_isspace(out.back()))
        {
            out.pop_back();
        }
        out += std::string(empty ? "" : ",") + "\"slots\":" + slotsJson + "}";
        return out.size() > MaxGenCapsBytes ? caps : out;
    }

    bool IsUnknownRequest(const Fields& reply)
    {
        return reply.size() >= 2 && reply[0] == "ERR" && reply[1] == "unknown request";
    }

    std::optional<std::string> ParseGenCapsReply(const Fields& reply)
    {
        if (reply.size() != 2 || reply[0] != "OK")
        {
            return std::nullopt;
        }
        std::optional<std::string> caps = HexDecode(reply[1]);
        if (!caps || caps->size() > MaxGenCapsBytes)
        {
            return std::nullopt;
        }
        return caps;
    }

    Fields EncodeGenFrame(const GenFrame& frame)
    {
        switch (frame.kind)
        {
        case GenFrame::Kind::File:
            return {"FILE", HexEncode(frame.text), std::to_string(frame.size)};
        case GenFrame::Kind::Log:
            return {"LOG", HexEncode(frame.text.substr(0, MaxGenLogLineBytes))};
        case GenFrame::Kind::Cancel:
            return {"CANCEL"};
        case GenFrame::Kind::Done:
            return {"DONE", std::to_string(std::clamp(frame.exitCode, 0, MaxGenExitCode))};
        case GenFrame::Kind::Fail:
            return {"FAIL", HexEncode(frame.text.substr(0, MaxGenReasonBytes))};
        }
        return {};
    }

    std::optional<GenFrame> ParseGenFrame(const Fields& fields)
    {
        if (fields.empty())
        {
            return std::nullopt;
        }
        GenFrame frame;
        const std::string& verb = fields[0];
        if (verb == "FILE" && fields.size() == 3)
        {
            const std::optional<std::string> name = HexDecode(fields[1]);
            const std::optional<uint64_t> size = WholeNumber(fields[2]);
            // Inputs check for a plain name themselves (ReceiveGenInputs).
            // Each direction holds its files to its own total (ReceiveGenInputs, the outputs' reader).
            if (!name || !ValidGenOutputName(*name) || !size || *size > MaxGenFileBytes)
            {
                return std::nullopt;
            }
            frame.kind = GenFrame::Kind::File;
            frame.text = *name;
            frame.size = *size;
            return frame;
        }
        if ((verb == "LOG" || verb == "FAIL") && fields.size() == 2)
        {
            const std::optional<std::string> text = HexDecode(fields[1]);
            const size_t limit = verb == "LOG" ? MaxGenLogLineBytes : MaxGenReasonBytes;
            if (!text || text->size() > limit)
            {
                return std::nullopt;
            }
            frame.kind = verb == "LOG" ? GenFrame::Kind::Log : GenFrame::Kind::Fail;
            frame.text = SanitizeText(*text, limit);
            return frame;
        }
        if (verb == "DONE" && fields.size() == 2)
        {
            const std::optional<uint64_t> code = WholeNumber(fields[1]);
            if (!code || *code > static_cast<uint64_t>(MaxGenExitCode))
            {
                return std::nullopt;
            }
            frame.kind = GenFrame::Kind::Done;
            frame.exitCode = static_cast<int>(*code);
            return frame;
        }
        if (verb == "CANCEL" && fields.size() == 1)
        {
            frame.kind = GenFrame::Kind::Cancel;
            return frame;
        }
        return std::nullopt;
    }

    std::string GenWorkerScript(const std::string& command, const std::string& verb, const std::string& argument,
        const std::vector<std::pair<std::string, std::string>>& environment)
    {
        std::string line = command + " " + verb;
        if (!argument.empty())
        {
            line += " " + Quote(argument);
        }
#ifdef _WIN32
        // PowerShell: one $env: line per variable.
        std::string exports;
        for (const auto& [name, value] : environment)
        {
            exports += "$env:" + name + " = " + QuotePowerShell(value) + "\n";
        }
        return exports + line + "\n";
#else
        std::string exports;
        for (const auto& [name, value] : environment)
        {
            exports += " " + name + "=" + Quote(value);
        }
        if (!exports.empty())
        {
            line = "export" + exports + "\n" + line;
        }
        return "{ " + line + "\n} 1>&3 2>&4 3>&- 4>&-\n";
#endif
    }

    std::vector<std::pair<std::string, std::string>> GenCommandEnvironment(const GenSettings& settings)
    {
        const bool on = settings.remoteCommands != nullptr && settings.remoteCommands->load();
        return {{"GIBSON_REMOTE_COMMANDS", on ? "1" : "0"}};
    }

    std::vector<std::string> GenWorkerArgv(const std::string& shell, const std::string& script)
    {
#ifdef _WIN32
        return {shell, "-NoProfile", "-Command", script};
#else
        return {shell, "-lic", script};
#endif
    }

    void LineSplitter::Feed(std::string_view bytes, const std::function<void(std::string)>& line)
    {
        for (const char c : bytes)
        {
            if (c == '\n' || c == '\r')
            {
                Flush(line);
                continue;
            }
            m_pending += c;
            if (m_pending.size() >= MaxGenLogLineBytes)
            {
                Flush(line);
            }
        }
    }

    void LineSplitter::Flush(const std::function<void(std::string)>& line)
    {
        if (!m_pending.empty())
        {
            line(std::move(m_pending));
            m_pending.clear();
        }
    }

    namespace
    {
        // Adds the files under `folder` (`prefix` is its place in out/, "" or ending in "/").
        bool ListOutputsIn(const std::string& folder, const std::string& prefix, int depth, std::vector<GenOutput>& outputs,
            uint64_t& total, std::string& error)
        {
            g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
            if (dir == nullptr)
            {
                return true;
            }
            while (const char* entry = g_dir_read_name(dir))
            {
                struct stat info{};
                const std::string path = folder + "/" + entry;
                const std::string name = prefix + entry;
                // lstat: a link is left out, never followed (to a file or a folder).
                if (!ValidGenName(entry) || !ValidGenOutputName(name) || lstat(path.c_str(), &info) != 0)
                {
                    continue;
                }
                if (S_ISDIR(info.st_mode))
                {
                    if (depth + 1 < MaxGenOutputDepth && !ListOutputsIn(path, name + "/", depth + 1, outputs, total, error))
                    {
                        return false;
                    }
                    continue;
                }
                if (!S_ISREG(info.st_mode))
                {
                    continue;
                }
                total += static_cast<uint64_t>(info.st_size);
                outputs.push_back({name, static_cast<uint64_t>(info.st_size)});
                if (outputs.size() > static_cast<size_t>(MaxGenFiles))
                {
                    error = "The job made too many files.";
                    return false;
                }
                if (total > MaxGenOutputBytes)
                {
                    error = "The job's files are too big.";
                    return false;
                }
            }
            return true;
        }

        // Makes the folders of output `name` under `outFolder` ("a/b/c.txt": a, a/b) and
        // gives the last one. Each must be a real folder: never a link, never a file.
        bool MakeOutputFolders(const std::string& outFolder, const std::string& name, std::string& folder)
        {
            folder = outFolder;
            size_t start = 0;
            for (size_t slash = name.find('/'); slash != std::string::npos; slash = name.find('/', start))
            {
                folder += "/" + name.substr(start, slash - start);
                start = slash + 1;
                if (g_mkdir(folder.c_str(), 0700) != 0 && errno != EEXIST)
                {
                    return false;
                }
                GStatBuf info{};
                if (g_lstat(folder.c_str(), &info) != 0 || !S_ISDIR(info.st_mode))
                {
                    return false;
                }
            }
            return true;
        }
    }

    bool ListGenOutputs(const std::string& folder, std::vector<GenOutput>& outputs, std::string& error)
    {
        outputs.clear();
        uint64_t total = 0;
        if (!ListOutputsIn(folder, "", 0, outputs, total, error))
        {
            return false;
        }
        std::sort(outputs.begin(), outputs.end(), [](const GenOutput& a, const GenOutput& b) { return a.name < b.name; });
        return true;
    }

    void RemoveTree(const std::string& path)
    {
        if (!path.empty())
        {
            nftw(path.c_str(), RemoveEntry, WalkFolders, FTW_DEPTH | FTW_PHYS);
        }
    }

    bool ReceiveGenInputs(Channel& channel, const std::string& folder, int count, std::string& why)
    {
        uint64_t total = 0;
        for (int i = 0; i < count; ++i)
        {
            Fields fields;
            if (!channel.ReadFrame(fields))
            {
                return false;
            }
            const std::optional<GenFrame> frame = ParseGenFrame(fields);
            if (frame && frame->kind == GenFrame::Kind::Cancel)
            {
                why = Cancelled;
                return false;
            }
            if (!frame || frame->kind != GenFrame::Kind::File || !ValidGenName(frame->text))
            {
                why = "bad request";
                return false;
            }
            total += frame->size;
            if (total > MaxGenInputBytes)
            {
                why = InputsTooBig;
                return false;
            }
            std::string error;
            if (!ReceiveGenFile(channel, folder + "/" + frame->text, frame->size, error))
            {
                why = channel.Closed() ? "" : "Cannot store the input " + frame->text + " (is a name sent twice?).";
                return false;
            }
        }
        return true;
    }

    bool SendGenFile(Channel& channel, const std::string& path, const std::string& name, uint64_t size)
    {
        uint64_t actual = 0;
        const int fd = OpenPlain(path, actual);
        if (fd < 0)
        {
            return false;
        }
        const bool ok = actual == size && SendFd(channel, fd, name, size, nullptr);
        close(fd);
        return ok;
    }

    bool ReceiveGenFile(Channel& channel, const std::string& path, uint64_t size, std::string& error)
    {
        const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, FileMode);
        std::vector<char> buffer(ChunkBytes);
        uint64_t left = size;
        bool written = fd >= 0;
        while (left > 0)
        {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
            if (!channel.ReadExactly(buffer.data(), want))
            {
                error = Lost;
                if (fd >= 0)
                {
                    close(fd);
                    unlink(path.c_str());
                }
                return false;
            }
            written = written && WriteAllFd(fd, buffer.data(), want);
            left -= want;
        }
        if (fd >= 0)
        {
            written = close(fd) == 0 && written;
        }
        if (!written)
        {
            error = "Cannot write " + path + ".";
            unlink(path.c_str());
            return false;
        }
        return true;
    }

    namespace
    {
        constexpr const char* NotUnderstood = "That computer sent something this Gibson does not understand.";

        // Why a request and its inputs cannot go out as they are; empty when they can.
        std::string CheckRequest(const GenRequest& request, const std::vector<std::string>& inputs)
        {
            if (request.spec.empty() || request.spec.size() > MaxGenSpecBytes)
            {
                return "The spec must be between 1 byte and " + std::to_string(MaxGenSpecBytes / 1024) + " KB.";
            }
            if (inputs.size() > static_cast<size_t>(MaxGenFiles))
            {
                return "Too many input files.";
            }
            std::set<std::string> names;
            for (const std::string& input : inputs)
            {
                g_autofree char* base = g_path_get_basename(input.c_str());
                if (!ValidGenName(base) || !names.insert(base).second)
                {
                    return std::string("Cannot send ") + input + ": inputs need distinct plain file names.";
                }
            }
            return {};
        }
    }

    std::string GenReplyError(const Fields& reply)
    {
        if (reply.empty())
        {
            return Lost;
        }
        if (reply[0] != "ERR" || reply.size() < 2)
        {
            return NotUnderstood;
        }
        if (reply[1] == "unknown request")
        {
            return "That computer's Gibson does not know detached jobs yet (update it first).";
        }
        return SanitizeText(reply[1], MaxGenReasonBytes);
    }

    GenOutcome GenJob::Run(const GenRequest& request, const std::vector<std::string>& inputs, const std::string& outFolder,
        const std::function<void(const std::string&)>& log)
    {
        GenOutcome outcome;
        outcome.error = CheckRequest(request, inputs);
        if (!outcome.error.empty())
        {
            return outcome;
        }

        // The worker may be quiet for a long time; the keepalive ends dead links.
        m_channel.SetIdleForever();
        GenRequest sent = request;
        sent.inputs = static_cast<int>(inputs.size());
        Fields reply;
        if (!Ask("GEN", sent, reply, outcome.needsDropped) || reply.empty() || reply[0] != "OK")
        {
            outcome.error = reply.size() > 1 ? SanitizeText(reply[1], MaxGenReasonBytes) : Lost;
            return outcome;
        }
        if (!SendInputs(inputs, outcome.error))
        {
            return outcome;
        }
        outcome.sent = true;
        Receive(outFolder, log, outcome);
        return outcome;
    }

    GenStartOutcome GenJob::Start(const GenRequest& request, const std::vector<std::string>& inputs)
    {
        GenStartOutcome outcome;
        outcome.error = CheckRequest(request, inputs);
        if (!outcome.error.empty())
        {
            return outcome;
        }
        GenRequest sent = request;
        sent.inputs = static_cast<int>(inputs.size());
        Fields reply;
        if (!Ask("GENSTART", sent, reply, outcome.needsDropped) || reply.size() != 2 || reply[0] != "OK")
        {
            outcome.error = GenReplyError(reply);
            return outcome;
        }
        outcome.id = reply[1];
        if (!SendInputs(inputs, outcome.error))
        {
            return outcome;
        }
        // From here it may be in line there, unless that computer says it refused it.
        outcome.sent = true;
        Fields last;
        if (!m_channel.ReadFrame(last))
        {
            outcome.error = Lost;
            return outcome;
        }
        if (const std::optional<GenStartReply> placed = ParseGenStartReply(last))
        {
            outcome.ok = placed->id == outcome.id;
            outcome.position = placed->position;
            outcome.error = outcome.ok ? std::string() : NotUnderstood;
            return outcome;
        }
        const std::optional<GenFrame> failed = ParseGenFrame(last);
        outcome.error = failed && failed->kind == GenFrame::Kind::Fail ? failed->text : NotUnderstood;
        outcome.sent = !(failed && failed->kind == GenFrame::Kind::Fail);
        return outcome;
    }

    bool GenJob::Ask(const char* verb, const GenRequest& request, Fields& reply, bool& needsDropped)
    {
        if (!m_channel.WriteFrame(EncodeRequestAs(verb, request)) || !m_channel.ReadFrame(reply))
        {
            return false;
        }
        if (!request.required.empty() && IsUnknownRequest(reply))
        {
            // A Gibson from before capabilities: it cannot say whether it offers them, so the job does not go without.
            reply = {"ERR", OlderThanCapabilities};
            return true;
        }
        if (request.needs.empty() || !IsUnknownRequest(reply))
        {
            return true;
        }
        // An older Gibson: it runs one job at a time, whatever the job needs.
        GenRequest plain = request;
        plain.needs.clear();
        needsDropped = true;
        reply.clear();
        return m_channel.WriteFrame(EncodeRequestAs(verb, plain)) && m_channel.ReadFrame(reply);
    }

    GenOutcome GenJob::Attach(const std::string& id, uint64_t from, const std::function<void(const GenAttachReply&)>& opened,
        const std::function<void(const std::string&)>& log)
    {
        GenOutcome outcome;
        // A queued job may wait for hours before its first line; the keepalive ends dead links.
        m_channel.SetIdleForever();
        Fields reply;
        if (!m_channel.WriteFrame(EncodeGenAttachRequest({id, from})) || !m_channel.ReadFrame(reply))
        {
            outcome.error = Lost;
            return outcome;
        }
        const std::optional<GenAttachReply> state = ParseGenAttachReply(reply);
        if (!state)
        {
            outcome.error = GenReplyError(reply);
            return outcome;
        }
        if (opened)
        {
            opened(*state);
        }
        // Only LOG and the end come; FILE would be a broken peer, and lands nowhere.
        Receive("", log, outcome);
        return outcome;
    }

    GenOutcome GenJob::Fetch(const std::string& id, bool remove, const std::string& outFolder)
    {
        GenOutcome outcome;
        m_channel.SetIdleForever();
        Fields reply;
        if (!m_channel.WriteFrame(EncodeGenFetchRequest({id, remove})) || !m_channel.ReadFrame(reply))
        {
            outcome.error = Lost;
            return outcome;
        }
        if (reply != Fields{"OK"})
        {
            outcome.error = GenReplyError(reply);
            return outcome;
        }
        Receive(outFolder, nullptr, outcome);
        return outcome;
    }

    bool KeepGenOutput(const std::string& partial, const std::string& folder, const std::string& wanted, const std::string& fingerprint,
        std::string& name)
    {
        // Under a name of its own when one of the user's files has that name (the
        // worker is the other computer's to write: it may name its output Makefile).
        // A file a job brought before carries the mark, and a new run replaces it.
        auto taken = [&](const std::string& candidate) {
            const std::string path = folder + "/" + candidate;
            GStatBuf info{};
            if (g_lstat(path.c_str(), &info) != 0)
            {
                return false;
            }
#ifndef _WIN32
            return !S_ISREG(info.st_mode) || !HasPathAttribute(path.c_str(), FromAttribute);
#else
            return true;
#endif
        };
#ifndef _WIN32
        // From that computer, wherever it is copied to: never launched as a program.
        // Where the folder's filesystem keeps no marks, each run gets new names instead.
        SetPathAttribute(partial.c_str(), FromAttribute, fingerprint.data(), fingerprint.size());
#else
        (void)fingerprint;
#endif
        name = UniqueName(wanted, taken);
        const std::string path = folder + "/" + name;
#ifdef _WIN32
        return rename(partial.c_str(), path.c_str()) == 0;
#else
        // Replaces only a regular file the mark says a job brought (checked just now);
        // anything else is never written over, even one that appeared since.
        const bool replacing = g_file_test(path.c_str(), G_FILE_TEST_EXISTS);
        if (replacing)
        {
            return rename(partial.c_str(), path.c_str()) == 0;
        }
        return RenameNoReplace(AT_FDCWD, partial.c_str(), AT_FDCWD, path.c_str()) == 0;
#endif
    }

    void GenJob::Receive(const std::string& outFolder, const std::function<void(const std::string&)>& log, GenOutcome& outcome)
    {
        uint64_t received = 0;
        Fields fields;
        while (m_channel.ReadFrame(fields))
        {
            const std::optional<GenFrame> frame = ParseGenFrame(fields);
            if (!frame)
            {
                outcome.error = NotUnderstood;
                return;
            }
            switch (frame->kind)
            {
            case GenFrame::Kind::Log:
                if (log)
                {
                    log(frame->text);
                }
                break;
            case GenFrame::Kind::File:
            {
                received += frame->size;
                if (outFolder.empty())
                {
                    outcome.error = NotUnderstood;
                    return;
                }
                if (outcome.files.size() >= static_cast<size_t>(MaxGenFiles) || received > MaxGenOutputBytes)
                {
                    outcome.error = "The job's files are too big.";
                    return;
                }
                // A file from a subfolder of out/ lands in the same subfolder here.
                const size_t slash = frame->text.rfind('/');
                const std::string subfolder = slash == std::string::npos ? "" : frame->text.substr(0, slash + 1);
                const std::string base = frame->text.substr(subfolder.size());
                std::string folder;
                if (!MakeOutputFolders(outFolder, frame->text, folder))
                {
                    outcome.error = "Cannot make the folder " + outFolder + "/" + subfolder + ".";
                    return;
                }
                const std::string partial = folder + "/" + base + PartialSuffix;
                unlink(partial.c_str());
                if (!ReceiveGenFile(m_channel, partial, frame->size, outcome.error))
                {
                    return;
                }
                std::string name;
                if (!KeepGenOutput(partial, folder, base, m_channel.PeerFingerprint(), name))
                {
                    unlink(partial.c_str());
                    outcome.error = "Cannot write " + outFolder + "/" + frame->text + ".";
                    return;
                }
                outcome.files.push_back(subfolder + name);
                break;
            }
            case GenFrame::Kind::Done:
                outcome.done = true;
                outcome.exitCode = frame->exitCode;
                return;
            case GenFrame::Kind::Fail:
                outcome.error = frame->text;
                return;
            case GenFrame::Kind::Cancel:
                outcome.error = NotUnderstood;
                return;
            }
        }
        outcome.error = m_cancel ? Cancelled : Lost;
    }

    bool GenJob::SendInputs(const std::vector<std::string>& inputs, std::string& error)
    {
        std::lock_guard lock(m_sending);
        uint64_t total = 0;
        for (const std::string& input : inputs)
        {
            g_autofree char* base = g_path_get_basename(input.c_str());
            uint64_t size = 0;
            const int fd = OpenPlain(input, size);
            if (fd < 0)
            {
                error = "Cannot read " + input + ".";
                m_channel.Close();
                return false;
            }
            total += size;
            const bool ok = total <= MaxGenInputBytes && SendFd(m_channel, fd, base, size, &m_cancel);
            close(fd);
            if (!ok)
            {
                error = m_cancel ? Cancelled : total > MaxGenInputBytes ? InputsTooBig : Lost;
                // Half a file was promised: the stream cannot go on, and dropping it stops the job there.
                m_channel.Close();
                return false;
            }
        }
        if (m_cancel)
        {
            error = Cancelled;
            m_channel.Close();
            return false;
        }
        m_sent = true;
        return true;
    }

    void GenJob::Cancel()
    {
        m_cancel = true;
        std::lock_guard lock(m_sending);
        if (m_sent)
        {
            GenFrame cancel;
            cancel.kind = GenFrame::Kind::Cancel;
            m_channel.WriteFrame(EncodeGenFrame(cancel));
        }
    }

    std::optional<GenProgress> ParseGenProgressLine(std::string_view line)
    {
        constexpr std::string_view Prefix = "PROGRESS ";
        if (line.substr(0, Prefix.size()) != Prefix)
        {
            return std::nullopt;
        }
        line.remove_prefix(Prefix.size());
        const size_t space = line.find(' ');
        const std::string number{line.substr(0, space)};
        char* end = nullptr;
        const double value = number.empty() ? 0 : std::strtod(number.c_str(), &end);
        if (number.empty() || end != number.c_str() + number.size() || !std::isfinite(value))
        {
            return std::nullopt;
        }
        GenProgress progress;
        progress.fraction = static_cast<float>(std::clamp(value, 0.0, 1.0));
        if (space != std::string_view::npos)
        {
            progress.message = SanitizeText(line.substr(space + 1), MaxGenStatusLineBytes);
        }
        return progress;
    }

    namespace
    {
        // A worker's reason or kinds, safe to show; empty stays empty (SanitizeText would say "?").
        std::string WorkerText(std::string_view text)
        {
            return text.empty() ? std::string() : SanitizeText(text, MaxGenWorkerTextBytes);
        }
    }

    bool ValidGenWorkerName(std::string_view name)
    {
        if (name.empty() || name.size() > MaxGenWorkerNameBytes || name.front() == '.')
        {
            return false;
        }
        return std::all_of(name.begin(), name.end(), [](char c) { return g_ascii_isalnum(c) || c == '.' || c == '_' || c == '-'; });
    }

    std::optional<std::string> ParseGenWorkerLine(std::string_view line)
    {
        constexpr std::string_view Prefix = "WORKER ";
        if (line.substr(0, Prefix.size()) != Prefix)
        {
            return std::nullopt;
        }
        line.remove_prefix(Prefix.size());
        while (!line.empty() && g_ascii_isspace(line.back()))
        {
            line.remove_suffix(1);
        }
        if (!ValidGenWorkerName(line))
        {
            return std::nullopt;
        }
        return std::string(line);
    }

    std::vector<PeerWorker> ParseGenWorkerList(std::string_view text)
    {
        std::vector<PeerWorker> workers;
        size_t start = 0;
        while (start < text.size() && workers.size() < MaxGenWorkers)
        {
            const size_t end = std::min(text.find('\n', start), text.size());
            std::string_view line = text.substr(start, end - start);
            start = end + 1;
            if (!line.empty() && line.back() == '\r')
            {
                line.remove_suffix(1);
            }
            std::vector<std::string_view> parts;
            size_t from = 0;
            while (parts.size() < 4)
            {
                const size_t tab = line.find('\t', from);
                parts.push_back(line.substr(from, tab == std::string_view::npos ? std::string_view::npos : tab - from));
                if (tab == std::string_view::npos)
                {
                    break;
                }
                from = tab + 1;
            }
            if (parts.size() < 2 || !ValidGenWorkerName(parts[0]) || (parts[1] != "0" && parts[1] != "1"))
            {
                continue;
            }
            const bool seen = std::any_of(workers.begin(), workers.end(), [&](const PeerWorker& w) { return w.name == parts[0]; });
            if (seen)
            {
                continue;
            }
            PeerWorker worker;
            worker.name = std::string(parts[0]);
            worker.ready = parts[1] == "1";
            worker.reason = parts.size() > 2 ? WorkerText(parts[2]) : std::string();
            worker.kinds = parts.size() > 3 ? WorkerText(parts[3]) : std::string();
            workers.push_back(std::move(worker));
        }
        return workers;
    }

    Fields EncodeGenWorkers(const std::vector<PeerWorker>& workers)
    {
        const size_t count = std::min(workers.size(), MaxGenWorkers);
        Fields frame{"WORKERS", std::to_string(count)};
        for (size_t i = 0; i < count; ++i)
        {
            const PeerWorker& worker = workers[i];
            frame.push_back(HexEncode(worker.name.substr(0, MaxGenWorkerNameBytes)));
            frame.push_back(worker.ready ? "1" : "0");
            frame.push_back(HexEncode(worker.reason.substr(0, MaxGenWorkerTextBytes)));
            frame.push_back(HexEncode(worker.kinds.substr(0, MaxGenWorkerTextBytes)));
        }
        return frame;
    }

    std::optional<std::vector<PeerWorker>> ParseGenWorkers(const Fields& frame)
    {
        constexpr size_t PerWorker = 4;
        size_t count = 0;
        if (frame.size() < 2 || frame[0] != "WORKERS")
        {
            return std::nullopt;
        }
        const auto [end, ec] = std::from_chars(frame[1].data(), frame[1].data() + frame[1].size(), count);
        if (ec != std::errc{} || end != frame[1].data() + frame[1].size() || count > MaxGenWorkers || frame.size() < 2 + count * PerWorker)
        {
            return std::nullopt;
        }
        std::vector<PeerWorker> workers;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t at = 2 + i * PerWorker;
            const std::optional<std::string> name = HexDecode(frame[at]);
            const std::optional<std::string> reason = HexDecode(frame[at + 2]);
            const std::optional<std::string> kinds = HexDecode(frame[at + 3]);
            if (!name || !ValidGenWorkerName(*name) || (frame[at + 1] != "0" && frame[at + 1] != "1") || !reason || !kinds)
            {
                return std::nullopt;
            }
            PeerWorker worker;
            worker.name = *name;
            worker.ready = frame[at + 1] == "1";
            worker.reason = WorkerText(*reason);
            worker.kinds = WorkerText(*kinds);
            workers.push_back(std::move(worker));
        }
        return workers;
    }

    void GenJobState::Start(const std::string& peer, const std::string& label, double startedAt, const std::string& id,
        const std::vector<std::string>& needs)
    {
        std::lock_guard lock(m_mutex);
        m_stop = false;
        m_job.running = true;
        m_job.peer = peer;
        m_job.label = label;
        m_job.worker.clear();
        m_job.id = id;
        m_job.needs = needs;
        m_job.startedAt = startedAt;
        m_job.progress = -1;
        m_job.message.clear();
        m_lines.clear();
    }

    std::optional<GenProgress> GenJobState::Line(std::string_view line)
    {
        std::optional<GenProgress> progress = ParseGenProgressLine(line);
        std::lock_guard lock(m_mutex);
        if (!m_job.running)
        {
            return std::nullopt;
        }
        if (progress)
        {
            m_job.progress = progress->fraction;
            m_job.message = progress->message;
            return progress;
        }
        if (std::optional<std::string> worker = ParseGenWorkerLine(line))
        {
            m_job.worker = std::move(*worker);
            return std::nullopt;
        }
        m_lines.push_back(SanitizeText(line, MaxGenStatusLineBytes));
        while (m_lines.size() > MaxGenStatusLines)
        {
            m_lines.pop_front();
        }
        return std::nullopt;
    }

    void GenJobState::End(const std::string& outcome, double now)
    {
        std::lock_guard lock(m_mutex);
        m_job.lastLabel = m_job.running ? m_job.label : m_job.lastLabel;
        m_job.lastOutcome = m_job.running ? outcome : m_job.lastOutcome;
        m_job.lastEndedAt = m_job.running ? now : m_job.lastEndedAt;
        m_job.running = false;
    }

    bool GenJobState::RequestStop()
    {
        std::lock_guard lock(m_mutex);
        if (!m_job.running)
        {
            return false;
        }
        m_stop = true;
        return true;
    }

    GenJobSnapshot GenJobState::Snapshot() const
    {
        std::lock_guard lock(m_mutex);
        GenJobSnapshot job = m_job;
        job.lines.assign(m_lines.begin(), m_lines.end());
        return job;
    }

    std::shared_ptr<GenJobState> GenBoard::Begin(const std::string& key, const std::string& peer, const std::string& label, double startedAt,
        const std::string& id, const std::vector<std::string>& needs)
    {
        auto state = std::make_shared<GenJobState>();
        state->Start(peer, label, startedAt, id, needs);
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_jobs.begin(), m_jobs.end(), [&](const auto& job) { return job.first == key; });
        if (found != m_jobs.end())
        {
            found->second = state;
        }
        else
        {
            m_jobs.emplace_back(key, state);
        }
        return state;
    }

    std::shared_ptr<GenJobState> GenBoard::Find(const std::string& key) const
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_jobs.begin(), m_jobs.end(), [&](const auto& job) { return job.first == key; });
        return found != m_jobs.end() ? found->second : nullptr;
    }

    void GenBoard::End(const std::string& key, const std::string& outcome, double now)
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_jobs.begin(), m_jobs.end(), [&](const auto& job) { return job.first == key; });
        if (found == m_jobs.end())
        {
            return;
        }
        found->second->End(outcome, now);
        const GenJobSnapshot ended = found->second->Snapshot();
        m_last.lastLabel = ended.lastLabel;
        m_last.lastOutcome = ended.lastOutcome;
        m_last.lastEndedAt = ended.lastEndedAt;
        m_jobs.erase(found);
    }

    std::vector<std::pair<std::string, GenJobSnapshot>> GenBoard::Running() const
    {
        std::vector<std::pair<std::string, GenJobSnapshot>> running;
        {
            std::lock_guard lock(m_mutex);
            for (const auto& [key, state] : m_jobs)
            {
                running.emplace_back(key, state->Snapshot());
            }
        }
        // A detached job found running when Gibson started began before the ones started since.
        std::stable_sort(running.begin(), running.end(), [](const auto& a, const auto& b) { return a.second.startedAt < b.second.startedAt; });
        return running;
    }

    GenJobSnapshot GenBoard::Last() const
    {
        std::lock_guard lock(m_mutex);
        return m_last;
    }

    int GenBoard::RequestStop(const std::function<bool(const GenJobSnapshot&)>& which)
    {
        std::vector<std::shared_ptr<GenJobState>> jobs;
        {
            std::lock_guard lock(m_mutex);
            for (const auto& [key, state] : m_jobs)
            {
                jobs.push_back(state);
            }
        }
        int asked = 0;
        for (const std::shared_ptr<GenJobState>& job : jobs)
        {
            if ((!which || which(job->Snapshot())) && job->RequestStop())
            {
                ++asked;
            }
        }
        return asked;
    }

    std::string GenBoard::NewAttachedKey()
    {
        std::lock_guard lock(m_mutex);
        return "attached-" + std::to_string(++m_attached);
    }

    namespace
    {
        std::string JsonNumber(double value)
        {
            char text[32];
            std::snprintf(text, sizeof(text), "%.3f", value);
            std::string out = text;
            // 12.500 -> 12.5, 3.000 -> 3
            while (out.back() == '0')
            {
                out.pop_back();
            }
            if (out.back() == '.')
            {
                out.pop_back();
            }
            return out;
        }
    }

    namespace
    {
        // One running job's fields, as GENSTATUS gives the first at the top and each in "jobs".
        std::string StatusFields(const GenJobSnapshot& job, const std::string& peerName, double now)
        {
            const double elapsed = std::max(0.0, now - job.startedAt);
            std::string out = "\"label\":" + JsonString(job.label) + ",\"for\":" + JsonString(peerName);
            if (!job.id.empty())
            {
                out += ",\"job\":" + JsonString(job.id);
            }
            out += ",\"elapsed\":" + JsonNumber(elapsed);
            out += ",\"progress\":" + (job.progress >= 0 ? JsonNumber(job.progress) : std::string("null"));
            out += ",\"message\":" + JsonString(job.message);
            // Linear from what has been done so far; nothing to go on before any progress.
            const bool estimate = job.progress > 0 && job.progress < 1;
            out += ",\"remaining\":" + (estimate ? JsonNumber(elapsed * (1 - job.progress) / job.progress) : std::string("null"));
            out += ",\"lines\":[";
            for (size_t i = 0; i < job.lines.size(); ++i)
            {
                out += (i ? "," : "") + JsonString(job.lines[i]);
            }
            return out + "]";
        }

        // "lifter for laptop: 42% · step 25000/60000 · running 12m, about 16m left", and its last lines.
        std::string StatusLine(const GenJobSnapshot& job, const std::string& peerName, double now, int queued)
        {
            const double elapsed = std::max(0.0, now - job.startedAt);
            std::string text = job.label + (peerName.empty() ? std::string() : " for " + peerName) + ":";
            if (job.progress >= 0)
            {
                text += " " + std::to_string(static_cast<int>(job.progress * 100)) + "%";
            }
            if (!job.message.empty())
            {
                text += (job.progress >= 0 ? " · " : " ") + job.message;
            }
            text += (job.progress >= 0 || !job.message.empty() ? " · " : " ") + std::string("running ") + FormatDuration(elapsed);
            if (job.progress > 0 && job.progress < 1)
            {
                text += ", about " + FormatDuration(elapsed * (1 - job.progress) / job.progress) + " left";
            }
            if (queued > 0)
            {
                text += " · " + std::to_string(queued) + " queued";
            }
            for (const std::string& line : job.lines)
            {
                text += "\n  " + line;
            }
            return text;
        }

        std::string NameAt(const GenStatusView& status, size_t i)
        {
            return i < status.names.size() ? status.names[i] : std::string();
        }

        GenStatusView OneJob(const GenJobSnapshot& job, const std::string& peerName)
        {
            GenStatusView view;
            if (job.running)
            {
                view.running = {job};
                view.names = {peerName};
            }
            view.last = job;
            view.queued = job.queued;
            return view;
        }
    }

    std::string GenStatusJson(const GenStatusView& status, double now)
    {
        const bool running = !status.running.empty();
        std::string out = "{\"running\":" + std::string(running ? "true" : "false");
        if (running)
        {
            out += "," + StatusFields(status.running.front(), NameAt(status, 0), now);
            // Every one, for callers that know several may run (and with what each needs).
            if (status.running.size() > 1 || !status.slotsJson.empty())
            {
                out += ",\"jobs\":[";
                for (size_t i = 0; i < status.running.size(); ++i)
                {
                    const GenJobSnapshot& job = status.running[i];
                    out += (i ? ",{" : "{") + StatusFields(job, NameAt(status, i), now) + ",\"worker\":" + JsonString(job.worker) + ",\"needs\":[";
                    for (size_t n = 0; n < job.needs.size(); ++n)
                    {
                        out += (n ? "," : "") + JsonString(job.needs[n]);
                    }
                    out += "]}";
                }
                out += "]";
            }
        }
        if (status.queued > 0)
        {
            out += ",\"queued\":" + std::to_string(status.queued);
        }
        if (!status.slotsJson.empty())
        {
            out += ",\"slots\":" + status.slotsJson;
        }
        if (!status.last.lastLabel.empty())
        {
            out += ",\"last\":{\"label\":" + JsonString(status.last.lastLabel) + ",\"outcome\":" + JsonString(status.last.lastOutcome) +
                ",\"ago\":" + JsonNumber(std::max(0.0, now - status.last.lastEndedAt)) + "}";
        }
        return out + "}";
    }

    namespace
    {
        // Another computer's text for a terminal: each line made safe, the line breaks kept.
        std::string SanitizeLines(std::string_view text)
        {
            std::string out;
            size_t start = 0;
            while (start <= text.size())
            {
                const size_t end = std::min(text.find('\n', start), text.size());
                out += (start ? "\n" : "") + SanitizeText(text.substr(start, end - start), MaxGenLogLineBytes);
                start = end + 1;
            }
            return out;
        }

        std::string JobsText(const GenStatusView& status, double now)
        {
            const GenJobSnapshot& last = status.last;
            if (status.running.empty())
            {
                std::string text = status.queued > 0 ? "Idle, " + std::to_string(status.queued) + " queued" : "Idle";
                if (!last.lastLabel.empty())
                {
                    text += " (last: " + last.lastLabel + ", " + last.lastOutcome + ", " + FormatDuration(std::max(0.0, now - last.lastEndedAt)) + " ago)";
                }
                return text;
            }
            // One job on a computer that runs one at a time reads as it always has.
            if (status.limit <= 1 && status.running.size() == 1)
            {
                return StatusLine(status.running.front(), NameAt(status, 0), now, status.queued);
            }
            std::string text = "Running " + (status.slotsText.empty() ? std::to_string(status.running.size()) + " jobs" : status.slotsText);
            if (status.queued > 0)
            {
                text += " · " + std::to_string(status.queued) + " queued";
            }
            for (size_t i = 0; i < status.running.size(); ++i)
            {
                text += "\n" + StatusLine(status.running[i], NameAt(status, i), now, 0);
            }
            return text;
        }
    }

    std::string GenStatusText(const GenStatusView& status, double now)
    {
        const std::string jobs = JobsText(status, now);
        return status.servicesText.empty() ? jobs : jobs + "\n" + status.servicesText;
    }

    std::string GenStatusJson(const GenJobSnapshot& job, const std::string& peerName, double now)
    {
        return GenStatusJson(OneJob(job, peerName), now);
    }

    std::string GenStatusText(const GenJobSnapshot& job, const std::string& peerName, double now)
    {
        return GenStatusText(OneJob(job, peerName), now);
    }

    Fields EncodeGenStatusReply(const GenStatusReply& reply)
    {
        return {"OK", HexEncode(reply.json), HexEncode(reply.text)};
    }

    std::optional<GenStatusReply> ParseGenStatusReply(const Fields& reply)
    {
        if (reply.size() < 3 || reply[0] != "OK")
        {
            return std::nullopt;
        }
        std::optional<std::string> json = HexDecode(reply[1]);
        std::optional<std::string> text = HexDecode(reply[2]);
        if (!json || !text || json->size() > MaxGenCapsBytes || text->size() > MaxGenCapsBytes)
        {
            return std::nullopt;
        }
        return GenStatusReply{std::move(*json), SanitizeLines(*text)};
    }

    namespace
    {
        constexpr size_t GenJobFirstFields = 8;
        constexpr size_t GenJobMoreFields = 5;

        int Permille(float progress)
        {
            return progress < 0 ? -1 : static_cast<int>(std::lround(std::clamp(progress, 0.0f, 1.0f) * 1000));
        }

        std::string WholeSeconds(double elapsed)
        {
            return std::to_string(static_cast<long long>(std::max(0.0, elapsed)));
        }

        template <typename Value>
        bool WholeField(const std::string& text, Value& value)
        {
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            return ec == std::errc{} && end == text.data() + text.size();
        }

        // A job's label, permille, message and elapsed seconds from `frame` at `at`; false for a bad one.
        bool ReadGenJob(const Fields& frame, size_t at, PeerGenJob& job)
        {
            const std::optional<std::string> label = HexDecode(frame[at]);
            const std::optional<std::string> message = HexDecode(frame[at + 2]);
            int permille = 0;
            long long elapsed = 0;
            if (!label || !message || !WholeField(frame[at + 1], permille) || permille < -1 || permille > 1000 || !WholeField(frame[at + 3], elapsed) ||
                elapsed < 0)
            {
                return false;
            }
            job.label = SanitizeText(*label, MaxGenLabelBytes);
            job.progress = permille < 0 ? -1.0f : static_cast<float>(permille) / 1000.0f;
            job.message = SanitizeText(*message, MaxGenStatusLineBytes);
            job.elapsed = static_cast<double>(elapsed);
            return true;
        }

        std::string WorkerField(const std::string& field)
        {
            const std::optional<std::string> worker = HexDecode(field);
            return worker && ValidGenWorkerName(*worker) ? *worker : std::string();
        }

        std::string JobIdField(const std::string& id)
        {
            return ValidGenJobId(id) ? id : std::string("-");
        }

        std::string QueueKind(const PeerQueuedJob& job)
        {
            std::string kind;
            if (job.core)
            {
                kind += 'c';
            }
            if (job.gpu)
            {
                kind += 'g';
            }
            return kind.empty() ? std::string("y") : kind;
        }

        bool QueueKindOf(const std::string& kind, bool& core, bool& gpu)
        {
            if (kind != "y" && kind != "g" && kind != "c" && kind != "cg")
            {
                return false;
            }
            core = kind.find('c') != std::string::npos;
            gpu = kind.find('g') != std::string::npos;
            return true;
        }

        std::vector<std::string> SplitCommas(const std::string& text)
        {
            std::vector<std::string> parts;
            size_t start = 0;
            while (start <= text.size())
            {
                const size_t comma = text.find(',', start);
                parts.push_back(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
                if (comma == std::string::npos)
                {
                    break;
                }
                start = comma + 1;
            }
            return parts;
        }
    }

    Fields EncodeGenJob(const PeerGenJob& job, const std::vector<PeerGenJob>& others)
    {
        Fields frame{"GENJOB", job.running ? "1" : "0", HexEncode(job.label.substr(0, MaxGenLabelBytes)), std::to_string(Permille(job.progress)),
            HexEncode(job.message.substr(0, MaxGenStatusLineBytes)), WholeSeconds(job.elapsed), HexEncode(job.worker.substr(0, MaxGenWorkerNameBytes)),
            std::to_string(std::max(0, job.queued))};
        const size_t more = job.running ? std::min(others.size(), static_cast<size_t>(MaxGenJobsAtOnce - 1)) : 0;
        frame.push_back(std::to_string(std::clamp(job.limit, 0, MaxGenJobsAtOnce)));
        frame.push_back(std::to_string(more));
        for (size_t i = 0; i < more; ++i)
        {
            const PeerGenJob& other = others[i];
            frame.push_back(HexEncode(other.label.substr(0, MaxGenLabelBytes)));
            frame.push_back(std::to_string(Permille(other.progress)));
            frame.push_back(HexEncode(other.message.substr(0, MaxGenStatusLineBytes)));
            frame.push_back(WholeSeconds(other.elapsed));
            frame.push_back(HexEncode(other.worker.substr(0, MaxGenWorkerNameBytes)));
        }
        // After all an older Gibson reads, so it ignores them: which of those jobs
        // hold a GPU slot (a 0 or 1 for each, the first job's first), and how many
        // GPU slots this computer has.
        std::string gpu(1, job.gpu ? '1' : '0');
        for (size_t i = 0; i < more; ++i)
        {
            gpu += others[i].gpu ? '1' : '0';
        }
        frame.push_back(gpu);
        frame.push_back(std::to_string(std::clamp(job.gpuSlots, 0, MaxGenJobsAtOnce)));
        // After everything an older Gibson reads. Q marks the waiting jobs and the
        // running jobs' ids, so a later field that is not Q is left alone.
        bool anyId = ValidGenJobId(job.id);
        for (size_t i = 0; i < more && !anyId; ++i)
        {
            anyId = ValidGenJobId(others[i].id);
        }
        if (anyId || !job.line.empty())
        {
            frame.push_back("Q");
            std::string ids = JobIdField(job.id);
            for (size_t i = 0; i < more; ++i)
            {
                ids += "," + JobIdField(others[i].id);
            }
            frame.push_back(ids);
            const size_t count = std::min(job.line.size(), MaxQueuedJobsTold);
            frame.push_back(std::to_string(count));
            for (size_t i = 0; i < count; ++i)
            {
                const PeerQueuedJob& waiting = job.line[i];
                frame.push_back(HexEncode(waiting.label.substr(0, MaxGenLabelBytes)));
                frame.push_back(JobIdField(waiting.id));
                frame.push_back(QueueKind(waiting));
            }
        }
        return frame;
    }

    std::optional<PeerGenJob> ParseGenJob(const Fields& frame, std::vector<PeerGenJob>* others)
    {
        if (others)
        {
            others->clear();
        }
        // Older Gibsons send six fields, without the worker.
        if (frame.size() < 6 || frame[0] != "GENJOB" || (frame[1] != "0" && frame[1] != "1"))
        {
            return std::nullopt;
        }
        PeerGenJob job;
        if (!ReadGenJob(frame, 2, job))
        {
            return std::nullopt;
        }
        job.running = frame[1] == "1";
        if (frame.size() > 6)
        {
            job.worker = WorkerField(frame[6]);
        }
        // Older Gibsons have no queue to tell about.
        int queued = 0;
        if (frame.size() > 7 && WholeField(frame[7], queued) && queued >= 0)
        {
            job.queued = std::min(queued, MaxGenJobsKept);
        }
        // Nor a limit, nor jobs beside the first: one at a time.
        int limit = 0;
        if (frame.size() > 8 && WholeField(frame[8], limit) && limit >= 0)
        {
            job.limit = std::min(limit, MaxGenJobsAtOnce);
        }
        size_t more = 0;
        const bool counted = frame.size() > 9 && WholeField(frame[9], more) && more < static_cast<size_t>(MaxGenJobsAtOnce) &&
                             frame.size() >= GenJobFirstFields + 2 + more * GenJobMoreFields;
        if (!counted)
        {
            more = 0;
        }
        std::vector<PeerGenJob> beside;
        if (job.running && counted)
        {
            for (size_t i = 0; i < more; ++i)
            {
                const size_t at = GenJobFirstFields + 2 + i * GenJobMoreFields;
                PeerGenJob other;
                other.running = true;
                if (!ReadGenJob(frame, at, other))
                {
                    // A bad one spoils the rest, not the first job.
                    beside.clear();
                    break;
                }
                other.worker = WorkerField(frame[at + 4]);
                beside.push_back(std::move(other));
            }
        }
        // Nor which jobs hold a GPU slot, nor how many there are.
        const size_t tail = GenJobFirstFields + 2 + more * GenJobMoreFields;
        if (counted && frame.size() >= tail + 2)
        {
            const std::string& gpu = frame[tail];
            if (gpu.size() == 1 + more && gpu.find_first_not_of("01") == std::string::npos)
            {
                job.gpu = gpu[0] == '1';
                for (size_t i = 0; i < beside.size() && beside.size() == more; ++i)
                {
                    beside[i].gpu = gpu[i + 1] == '1';
                }
            }
            int slots = 0;
            if (WholeField(frame[tail + 1], slots) && slots >= 0)
            {
                job.gpuSlots = std::min(slots, MaxGenJobsAtOnce);
            }
        }
        // Waiting jobs, and which running job is which, when this Gibson said so.
        if (counted && frame.size() > tail + 2 && frame[tail + 2] == "Q" && frame.size() >= tail + 5)
        {
            const std::vector<std::string> ids = SplitCommas(frame[tail + 3]);
            if (ids.size() == 1 + beside.size())
            {
                auto take = [](const std::string& token) { return token == "-" || !ValidGenJobId(token) ? std::string() : token; };
                job.id = take(ids[0]);
                for (size_t i = 0; i < beside.size(); ++i)
                {
                    beside[i].id = take(ids[i + 1]);
                }
            }
            size_t count = 0;
            if (WholeField(frame[tail + 4], count) && count <= MaxQueuedJobsTold && frame.size() >= tail + 5 + count * 3)
            {
                std::vector<PeerQueuedJob> line;
                bool ok = true;
                for (size_t i = 0; i < count && ok; ++i)
                {
                    const size_t at = tail + 5 + i * 3;
                    const std::optional<std::string> label = HexDecode(frame[at]);
                    bool core = false;
                    bool gpu = false;
                    if (!label || !QueueKindOf(frame[at + 2], core, gpu))
                    {
                        ok = false;
                        break;
                    }
                    PeerQueuedJob waiting;
                    waiting.label = SanitizeText(*label, MaxGenLabelBytes);
                    waiting.id = frame[at + 1] == "-" || !ValidGenJobId(frame[at + 1]) ? std::string() : frame[at + 1];
                    waiting.core = core;
                    waiting.gpu = gpu;
                    line.push_back(std::move(waiting));
                }
                if (ok)
                {
                    job.line = std::move(line);
                }
            }
        }
        if (others)
        {
            *others = std::move(beside);
        }
        return job;
    }


    // ---- Detached jobs ----

    namespace
    {
        constexpr size_t MinJobIdChars = 8;
        constexpr size_t MaxJobIdChars = 32;
        constexpr size_t NewJobIdChars = 12;
        constexpr size_t MaxBootIdChars = 64;
        // In /proc/<pid>/stat, after the ")" that ends the name: the state, then field 4 on; the start time is field 22.
        constexpr size_t StartFieldAfterName = 22 - 3;

        constexpr GenJobPhase Phases[] = {GenJobPhase::Receiving, GenJobPhase::Queued, GenJobPhase::Running, GenJobPhase::Done,
            GenJobPhase::Failed, GenJobPhase::Cancelled};

        std::string JsonText(const std::map<std::string, JsonValue>& object, const char* key)
        {
            const auto found = object.find(key);
            const std::string* text = found != object.end() ? std::get_if<std::string>(&found->second) : nullptr;
            return text ? *text : std::string();
        }

        std::optional<double> JsonNumberOf(const std::map<std::string, JsonValue>& object, const char* key)
        {
            const auto found = object.find(key);
            const double* number = found != object.end() ? std::get_if<double>(&found->second) : nullptr;
            if (!number || !std::isfinite(*number))
            {
                return std::nullopt;
            }
            return *number;
        }

        std::string Seconds(double seconds)
        {
            return JsonNumber(std::max(0.0, seconds));
        }

        std::string NullOr(bool known, const std::string& value)
        {
            return known ? value : std::string("null");
        }

        // How long a job has run: until now while it runs, until it ended afterwards.
        double RanFor(const GenJobRecord& job, double now)
        {
            if (job.startedAt <= 0)
            {
                return 0;
            }
            return std::max(0.0, (job.endedAt > 0 ? job.endedAt : now) - job.startedAt);
        }

        std::optional<GenJobPhase> PhaseField(const std::string& field)
        {
            const std::optional<GenJobPhase> phase = ParseGenJobPhase(field);
            if (!phase || *phase == GenJobPhase::Receiving)
            {
                return std::nullopt;
            }
            return phase;
        }
    }

    std::string_view GenJobPhaseName(GenJobPhase phase)
    {
        switch (phase)
        {
        case GenJobPhase::Receiving:
            return "receiving";
        case GenJobPhase::Queued:
            return "queued";
        case GenJobPhase::Running:
            return "running";
        case GenJobPhase::Done:
            return "done";
        case GenJobPhase::Failed:
            return "failed";
        case GenJobPhase::Cancelled:
            return "cancelled";
        }
        return "failed";
    }

    std::optional<GenJobPhase> ParseGenJobPhase(std::string_view name)
    {
        for (const GenJobPhase phase : Phases)
        {
            if (GenJobPhaseName(phase) == name)
            {
                return phase;
            }
        }
        return std::nullopt;
    }

    bool ValidGenJobId(std::string_view id)
    {
        return id.size() >= MinJobIdChars && id.size() <= MaxJobIdChars &&
               std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'); });
    }

    std::string NewGenJobId()
    {
        static constexpr char Digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
        std::string id;
        for (size_t i = 0; i < NewJobIdChars; ++i)
        {
            id += Digits[g_random_int_range(0, static_cast<gint32>(sizeof(Digits) - 1))];
        }
        return id;
    }

    std::string EncodeGenJobRecord(const GenJobRecord& job)
    {
        std::string out = "{\n  \"id\": " + JsonString(job.id);
        out += ",\n  \"label\": " + JsonString(job.label);
        out += ",\n  \"peer\": " + JsonString(job.peer);
        out += ",\n  \"state\": " + JsonString(GenJobPhaseName(job.phase));
        out += ",\n  \"seq\": " + std::to_string(job.seq);
        out += ",\n  \"sentAt\": " + JsonNumber(job.sentAt);
        out += ",\n  \"startedAt\": " + JsonNumber(job.startedAt);
        out += ",\n  \"endedAt\": " + JsonNumber(job.endedAt);
        out += ",\n  \"exitCode\": " + std::to_string(job.exitCode);
        out += ",\n  \"outcome\": " + JsonString(job.outcome);
        out += ",\n  \"worker\": " + JsonString(job.worker);
        out += ",\n  \"progress\": " + (job.progress >= 0 ? JsonNumber(job.progress) : std::string("-1"));
        out += ",\n  \"message\": " + JsonString(job.message);
        out += ",\n  \"pid\": " + std::to_string(job.pid);
        out += ",\n  \"pidStart\": " + std::to_string(job.pidStart);
        out += ",\n  \"boot\": " + JsonString(job.boot);
        out += ",\n  \"needs\": " + JsonString(JoinGenNeeds(job.needs));
        out += ",\n  \"slots\": " + JsonString(EncodeGenSlots(job.slots));
        return out + "\n}\n";
    }

    std::optional<GenJobRecord> ParseGenJobRecord(std::string_view json)
    {
        const auto object = ParseFlatJson(json);
        if (!object)
        {
            return std::nullopt;
        }
        GenJobRecord job;
        job.id = JsonText(*object, "id");
        const std::optional<GenJobPhase> phase = ParseGenJobPhase(JsonText(*object, "state"));
        const std::optional<double> seq = JsonNumberOf(*object, "seq");
        if (!ValidGenJobId(job.id) || !phase || !seq || *seq < 0)
        {
            return std::nullopt;
        }
        job.phase = *phase;
        job.seq = static_cast<uint64_t>(*seq);
        job.label = SanitizeText(JsonText(*object, "label"), MaxGenLabelBytes);
        job.peer = JsonText(*object, "peer");
        job.sentAt = JsonNumberOf(*object, "sentAt").value_or(0);
        job.startedAt = JsonNumberOf(*object, "startedAt").value_or(0);
        job.endedAt = JsonNumberOf(*object, "endedAt").value_or(0);
        job.exitCode = static_cast<int>(std::clamp(JsonNumberOf(*object, "exitCode").value_or(-1), -1.0, static_cast<double>(MaxGenExitCode)));
        job.outcome = JsonText(*object, "outcome");
        const std::string worker = JsonText(*object, "worker");
        job.worker = ValidGenWorkerName(worker) ? worker : std::string();
        const double progress = JsonNumberOf(*object, "progress").value_or(-1);
        job.progress = progress < 0 ? -1.0f : static_cast<float>(std::min(progress, 1.0));
        job.message = JsonText(*object, "message");
        const double pid = JsonNumberOf(*object, "pid").value_or(0);
        job.pid = pid > 1 && pid < std::numeric_limits<int>::max() ? static_cast<int>(pid) : 0;
        job.pidStart = static_cast<uint64_t>(std::max(0.0, JsonNumberOf(*object, "pidStart").value_or(0)));
        job.boot = JsonText(*object, "boot").substr(0, MaxBootIdChars);
        // Not there: a job from an older Gibson (GenJobs decides what it needs).
        job.needs = ParseGenNeeds(JsonText(*object, "needs")).value_or(std::vector<std::string>{});
        job.slots = ParseGenSlots(JsonText(*object, "slots")).value_or(GenSlotMap{});
        return job;
    }

    std::string GenJobsJson(const std::vector<GenJobListing>& jobs, bool attached, double now)
    {
        std::string out = "{\"attached\":" + std::string(attached ? "true" : "false") + ",\"jobs\":[";
        for (size_t i = 0; i < jobs.size(); ++i)
        {
            const GenJobRecord& job = jobs[i].record;
            out += i ? "," : "";
            out += "{\"id\":" + JsonString(job.id) + ",\"label\":" + JsonString(job.label) + ",\"for\":" + JsonString(jobs[i].peerName) +
                   ",\"peer\":" + JsonString(job.peer) + ",\"state\":" + JsonString(GenJobPhaseName(job.phase));
            out += ",\"position\":" + NullOr(jobs[i].position > 0, std::to_string(jobs[i].position));
            out += ",\"sent\":" + Seconds(now - job.sentAt);
            out += ",\"ran\":" + NullOr(job.startedAt > 0, Seconds(RanFor(job, now)));
            out += ",\"ended\":" + NullOr(job.endedAt > 0, Seconds(now - job.endedAt));
            out += ",\"progress\":" + NullOr(job.progress >= 0, JsonNumber(job.progress));
            out += ",\"message\":" + JsonString(job.message);
            out += ",\"exitCode\":" + NullOr(job.exitCode >= 0, std::to_string(job.exitCode));
            out += ",\"outcome\":" + JsonString(job.outcome) + ",\"worker\":" + JsonString(job.worker);
            out += ",\"needs\":[";
            for (size_t n = 0; n < job.needs.size(); ++n)
            {
                out += (n ? "," : "") + JsonString(job.needs[n]);
            }
            out += "],\"slots\":{";
            bool first = true;
            for (const auto& [resource, slot] : job.slots)
            {
                out += (first ? "" : ",") + JsonString(resource) + ":" + std::to_string(slot);
                first = false;
            }
            out += "}}";
        }
        return out + "]}";
    }

    std::string GenJobsText(const std::vector<GenJobListing>& jobs, bool attached, double now)
    {
        std::string text;
        size_t width = 0;
        for (const GenJobListing& job : jobs)
        {
            width = std::max(width, GenJobPhaseName(job.record.phase).size());
        }
        for (const GenJobListing& listing : jobs)
        {
            const GenJobRecord& job = listing.record;
            std::string state(GenJobPhaseName(job.phase));
            state.resize(width, ' ');
            text += job.id + "  " + state + "  ";
            if (job.phase == GenJobPhase::Queued)
            {
                text += "#" + std::to_string(listing.position) + " · ";
            }
            text += job.label + (listing.peerName.empty() ? std::string() : " for " + listing.peerName);
            // What it needs, when it is not what a job needs by default.
            if (!job.needs.empty() && job.needs != std::vector<std::string>{DefaultGenResource} && !GenJobEnded(job.phase))
            {
                text += " · needs " + JoinGenNeeds(job.needs);
            }
            if (job.phase == GenJobPhase::Queued)
            {
                text += " · sent " + FormatDuration(std::max(0.0, now - job.sentAt)) + " ago";
            }
            else if (job.phase == GenJobPhase::Running)
            {
                if (job.progress >= 0)
                {
                    text += " · " + std::to_string(static_cast<int>(job.progress * 100)) + "%";
                }
                if (!job.message.empty())
                {
                    text += " · " + job.message;
                }
                text += " · running " + FormatDuration(RanFor(job, now));
            }
            else
            {
                text += " · " + job.outcome + " · ended " + FormatDuration(std::max(0.0, now - job.endedAt)) + " ago";
            }
            text += "\n";
        }
        if (attached)
        {
            text += "An attached job runs now (gibson-gen status).\n";
        }
        if (text.empty())
        {
            text = "No detached jobs.\n";
        }
        text.pop_back();
        return text;
    }

    Fields EncodeGenStartReply(const GenStartReply& reply)
    {
        if (reply.position <= 0)
        {
            return {"STARTED", reply.id};
        }
        return {"QUEUED", reply.id, std::to_string(reply.position)};
    }

    std::optional<GenStartReply> ParseGenStartReply(const Fields& reply)
    {
        if (reply.size() >= 2 && reply[0] == "STARTED" && ValidGenJobId(reply[1]))
        {
            return GenStartReply{reply[1], 0};
        }
        const std::optional<uint64_t> position = reply.size() >= 3 ? WholeNumber(reply[2]) : std::nullopt;
        if (reply.size() >= 3 && reply[0] == "QUEUED" && ValidGenJobId(reply[1]) && position && *position >= 1 &&
            *position <= static_cast<uint64_t>(MaxGenJobsKept))
        {
            return GenStartReply{reply[1], static_cast<int>(*position)};
        }
        return std::nullopt;
    }

    Fields EncodeGenAttachRequest(const GenAttachRequest& request)
    {
        return {"GENATTACH", request.id, std::to_string(request.from)};
    }

    std::optional<GenAttachRequest> ParseGenAttachRequest(const Fields& fields)
    {
        const std::optional<uint64_t> from = fields.size() == 3 ? WholeNumber(fields[2]) : std::nullopt;
        if (fields.size() != 3 || fields[0] != "GENATTACH" || !ValidGenJobId(fields[1]) || !from)
        {
            return std::nullopt;
        }
        return GenAttachRequest{fields[1], *from};
    }

    Fields EncodeGenFetchRequest(const GenFetchRequest& request)
    {
        return {"GENFETCH", request.id, request.remove ? "1" : "0"};
    }

    std::optional<GenFetchRequest> ParseGenFetchRequest(const Fields& fields)
    {
        if (fields.size() != 3 || fields[0] != "GENFETCH" || !ValidGenJobId(fields[1]) || (fields[2] != "0" && fields[2] != "1"))
        {
            return std::nullopt;
        }
        return GenFetchRequest{fields[1], fields[2] == "1"};
    }

    std::optional<std::string> ParseGenJobIdRequest(const Fields& fields, std::string_view verb)
    {
        if (fields.size() != 2 || fields[0] != verb || !ValidGenJobId(fields[1]))
        {
            return std::nullopt;
        }
        return fields[1];
    }

    Fields EncodeGenAttachReply(const GenAttachReply& reply)
    {
        return {"OK", std::string(GenJobPhaseName(reply.phase)), std::to_string(std::max(0, reply.position))};
    }

    std::optional<GenAttachReply> ParseGenAttachReply(const Fields& reply)
    {
        const std::optional<GenJobPhase> phase = reply.size() >= 2 && reply[0] == "OK" ? PhaseField(reply[1]) : std::nullopt;
        if (!phase)
        {
            return std::nullopt;
        }
        GenAttachReply parsed;
        parsed.phase = *phase;
        const std::optional<uint64_t> position = reply.size() >= 3 ? WholeNumber(reply[2]) : std::nullopt;
        parsed.position = position && *position <= static_cast<uint64_t>(MaxGenJobsKept) ? static_cast<int>(*position) : 0;
        return parsed;
    }

    GenJobEnd DecideGenJobEnd(const GenJobTrace& trace, int timeoutSeconds, bool watched)
    {
        GenJobEnd end;
        end.exitCode = trace.status ? std::clamp(*trace.status, 0, MaxGenExitCode) : -1;
        if (trace.cancelled)
        {
            end.phase = GenJobPhase::Cancelled;
            end.outcome = trace.cancelReason.empty() ? std::string(Cancelled) : SanitizeText(trace.cancelReason, MaxGenReasonBytes);
        }
        else if (trace.timedOut)
        {
            end.phase = GenJobPhase::Failed;
            end.outcome = "Stopped after " + std::to_string(timeoutSeconds) + " seconds (gen-timeout).";
        }
        else if (trace.oom)
        {
            // Its exit code still goes back (a worker may have left a result), with why it stopped.
            end.phase = trace.status ? GenJobPhase::Done : GenJobPhase::Failed;
            end.outcome = (trace.status ? "exit " + std::to_string(end.exitCode) + ": " : std::string()) + DescribeJobOom(*trace.oom);
        }
        else if (trace.status)
        {
            end.phase = GenJobPhase::Done;
            end.outcome = "exit " + std::to_string(end.exitCode);
        }
        else
        {
            end.phase = GenJobPhase::Failed;
            end.outcome = watched ? "It stopped without an exit code (was it killed?)." : "It stopped without an exit code while Gibson was not running.";
        }
        return end;
    }

    std::optional<ProcStat> ParseProcStat(std::string_view text)
    {
        // The name may hold spaces and parentheses: what follows the last ")" is plain.
        const size_t close = text.rfind(')');
        if (close == std::string_view::npos)
        {
            return std::nullopt;
        }
        std::vector<std::string_view> fields;
        size_t at = close + 1;
        while (at < text.size() && fields.size() <= StartFieldAfterName)
        {
            while (at < text.size() && text[at] == ' ')
            {
                ++at;
            }
            const size_t end = std::min(text.find(' ', at), text.size());
            if (end > at)
            {
                fields.push_back(text.substr(at, end - at));
            }
            at = end;
        }
        if (fields.size() <= StartFieldAfterName || fields[0].size() != 1)
        {
            return std::nullopt;
        }
        std::string start(fields[StartFieldAfterName]);
        while (!start.empty() && g_ascii_isspace(start.back()))
        {
            start.pop_back();
        }
        const std::optional<uint64_t> ticks = WholeNumber(start);
        if (!ticks)
        {
            return std::nullopt;
        }
        return ProcStat{fields[0][0], *ticks};
    }

    std::string GenSupervisorScript()
    {
        // $1 seconds, $2 the shell, $3 the worker script. The trap keeps this
        // shell alive through the TERM a cancel or the watchdog sends the whole
        // group, so it can still write the worker's exit code; sh runs a trap
        // only once the foreground worker has ended. The watchdog's sleep is
        // killed with it, so nothing is left behind once the job is over. The
        // cgroup's out-of-memory kills, counted before and after the worker, go
        // in `oom` when it grew (JobScope.h).
        return "echo $$ > pid\n" + JobOomBefore() + "oomto=oom\n" +
               "trap 'stopping=1' TERM INT HUP\n"
               "(\n"
               "  trap 'kill \"$s\" 2>/dev/null; exit 0' TERM\n"
               "  sleep \"$1\" & s=$!\n"
               "  wait \"$s\" || exit 0\n"
               "  trap '' TERM\n"
               "  : > timed-out\n"
               "  kill -TERM 0\n"
               "  sleep 5\n"
               "  kill -KILL 0\n"
               ") &\n"
               "watchdog=$!\n"
               "\"$2\" -lic \"$3\" 3>>log 4>>log\n"
               "code=$?\n"
               "kill \"$watchdog\" 2>/dev/null\n" +
               JobOomAfter() + "echo \"$code\" > status.partial && mv -f status.partial status\n";
    }

    std::vector<std::string> GenSupervisorArgv(int timeoutSeconds, const std::string& shell, const std::string& workerScript)
    {
#ifdef _WIN32
        const std::string self = ExecutablePath();
        g_autofree char* folder = self.empty() ? nullptr : g_path_get_dirname(self.c_str());
        g_autofree char* program = g_build_filename(folder ? folder : ".", "gibson-gen.exe", nullptr);
        return {program, "supervise", std::to_string(std::max(1, timeoutSeconds)), shell, workerScript};
#else
        return {"/bin/sh", "-c", GenSupervisorScript(), "gibson-job", std::to_string(std::max(1, timeoutSeconds)), shell, workerScript};
#endif
    }

    bool AskGenJobs(Channel& channel, GenStatusReply& reply, std::string& error)
    {
        Fields answer;
        if (!channel.WriteFrame({"GENJOBS"}) || !channel.ReadFrame(answer))
        {
            error = Lost;
            return false;
        }
        const std::optional<GenStatusReply> parsed = ParseGenStatusReply(answer);
        if (!parsed)
        {
            error = GenReplyError(answer);
            return false;
        }
        reply = *parsed;
        return true;
    }

    std::optional<GenJobPhase> CancelGenJob(Channel& channel, const std::string& id, std::string& error)
    {
        Fields answer;
        // The other end waits for a running job to stop before it answers.
        channel.SetIdleForever();
        if (!channel.WriteFrame({"GENCANCEL", id}) || !channel.ReadFrame(answer))
        {
            error = Lost;
            return std::nullopt;
        }
        const std::optional<GenAttachReply> state = ParseGenAttachReply(answer);
        if (!state)
        {
            error = GenReplyError(answer);
            return std::nullopt;
        }
        return state->phase;
    }

    bool RemoveGenJob(Channel& channel, const std::string& id, std::string& error)
    {
        Fields answer;
        if (!channel.WriteFrame({"GENREMOVE", id}) || !channel.ReadFrame(answer))
        {
            error = Lost;
            return false;
        }
        if (answer != Fields{"OK"})
        {
            error = GenReplyError(answer);
            return false;
        }
        return true;
    }

    std::optional<int> StopGenService(Channel& channel, const std::string& name, std::string& output, std::string& error)
    {
        Fields answer;
        if (!channel.WriteFrame(EncodeGenStopServiceRequest(name)) || !channel.ReadFrame(answer))
        {
            error = Lost;
            return std::nullopt;
        }
        if (IsUnknownRequest(answer))
        {
            error = "That computer's Gibson does not know services yet (update it first).";
            return std::nullopt;
        }
        if (answer.size() != 3 || answer[0] != "OK")
        {
            error = GenReplyError(answer);
            return std::nullopt;
        }
        int code = 0;
        const auto [end, ec] = std::from_chars(answer[1].data(), answer[1].data() + answer[1].size(), code);
        const std::optional<std::string> printed = HexDecode(answer[2]);
        if (ec != std::errc{} || end != answer[1].data() + answer[1].size() || !printed)
        {
            error = NotUnderstood;
            return std::nullopt;
        }
        output = *printed;
        return code;
    }
}
