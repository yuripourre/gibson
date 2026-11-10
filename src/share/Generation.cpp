#include "Generation.h"

#include "Names.h"
#include "RemoteExec.h"

#include <fcntl.h>
#include <ftw.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr int DecimalBase = 10;
        constexpr size_t MaxNumberChars = 20;
        constexpr size_t RequestFields = 4;
        constexpr int FileMode = 0600;
        // Open folders nftw may hold while it walks a job folder.
        constexpr int WalkFolders = 16;
        constexpr const char* PartialSuffix = ".partial";
        constexpr const char* Lost = "The connection was lost.";
        constexpr const char* Cancelled = "Cancelled.";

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

    Fields EncodeGenRequest(const GenRequest& request)
    {
        return {"GEN", HexEncode(SanitizeText(request.label, MaxGenLabelBytes)), HexEncode(request.spec), std::to_string(request.inputs)};
    }

    std::optional<GenRequest> ParseGenRequest(const Fields& fields, std::string& error)
    {
        error = "bad request";
        if (fields.size() != RequestFields || fields[0] != "GEN")
        {
            return std::nullopt;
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
        return request;
    }

    Fields EncodeGenCapsReply(const std::string& caps)
    {
        return {"OK", HexEncode(caps)};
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
            if (!name || !ValidGenName(*name) || !size || *size > MaxGenOutputBytes)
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

    std::string GenWorkerScript(const std::string& command, const std::string& verb, const std::string& argument)
    {
        std::string line = command + " " + verb;
        if (!argument.empty())
        {
            line += " " + Quote(argument);
        }
        return "{ " + line + "\n} 1>&3 2>&4 3>&- 4>&-\n";
    }

    std::vector<std::string> GenWorkerArgv(const std::string& shell, const std::string& script)
    {
        return {shell, "-lic", script};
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

    bool ListGenOutputs(const std::string& folder, std::vector<GenOutput>& outputs, std::string& error)
    {
        outputs.clear();
        g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
        if (dir == nullptr)
        {
            return true;
        }
        uint64_t total = 0;
        while (const char* name = g_dir_read_name(dir))
        {
            struct stat info{};
            const std::string path = folder + "/" + name;
            if (!ValidGenName(name) || lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode))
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

    GenOutcome GenJob::Run(const GenRequest& request, const std::vector<std::string>& inputs, const std::string& outFolder,
        const std::function<void(const std::string&)>& log)
    {
        GenOutcome outcome;
        if (request.spec.empty() || request.spec.size() > MaxGenSpecBytes)
        {
            outcome.error = "The spec must be between 1 byte and " + std::to_string(MaxGenSpecBytes / 1024) + " KB.";
            return outcome;
        }
        if (inputs.size() > static_cast<size_t>(MaxGenFiles))
        {
            outcome.error = "Too many input files.";
            return outcome;
        }
        std::set<std::string> names;
        for (const std::string& input : inputs)
        {
            g_autofree char* base = g_path_get_basename(input.c_str());
            if (!ValidGenName(base) || !names.insert(base).second)
            {
                outcome.error = std::string("Cannot send ") + input + ": inputs need distinct plain file names.";
                return outcome;
            }
        }

        // The worker may be quiet for a long time; the keepalive ends dead links.
        m_channel.SetIdleForever();
        GenRequest sent = request;
        sent.inputs = static_cast<int>(inputs.size());
        Fields reply;
        if (!m_channel.WriteFrame(EncodeGenRequest(sent)) || !m_channel.ReadFrame(reply) || reply.empty() || reply[0] != "OK")
        {
            outcome.error = reply.size() > 1 ? SanitizeText(reply[1], MaxGenReasonBytes) : Lost;
            return outcome;
        }
        if (!SendInputs(inputs, outcome.error))
        {
            return outcome;
        }

        uint64_t received = 0;
        Fields fields;
        while (m_channel.ReadFrame(fields))
        {
            const std::optional<GenFrame> frame = ParseGenFrame(fields);
            if (!frame)
            {
                outcome.error = "That computer sent something this Gibson does not understand.";
                return outcome;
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
                if (outcome.files.size() >= static_cast<size_t>(MaxGenFiles) || received > MaxGenOutputBytes)
                {
                    outcome.error = "The job's files are too big.";
                    return outcome;
                }
                const std::string path = outFolder + "/" + frame->text;
                const std::string partial = path + PartialSuffix;
                unlink(partial.c_str());
                if (!ReceiveGenFile(m_channel, partial, frame->size, outcome.error))
                {
                    return outcome;
                }
                if (rename(partial.c_str(), path.c_str()) != 0)
                {
                    unlink(partial.c_str());
                    outcome.error = "Cannot write " + path + ".";
                    return outcome;
                }
                outcome.files.push_back(frame->text);
                break;
            }
            case GenFrame::Kind::Done:
                outcome.done = true;
                outcome.exitCode = frame->exitCode;
                return outcome;
            case GenFrame::Kind::Fail:
                outcome.error = frame->text;
                return outcome;
            case GenFrame::Kind::Cancel:
                outcome.error = "That computer sent something this Gibson does not understand.";
                return outcome;
            }
        }
        outcome.error = m_cancel ? Cancelled : Lost;
        return outcome;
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
                error = m_cancel ? Cancelled : total > MaxGenInputBytes ? "The inputs are too big (2 GB at most)." : Lost;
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
}
