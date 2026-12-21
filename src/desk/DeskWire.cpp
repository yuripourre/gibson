#include "DeskWire.h"

#include <glib.h>

#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace Gibson::Desk
{
    namespace
    {
        constexpr const char* SocketFolder = "gibson";
        constexpr const char* SocketName = "desk.sock";
        constexpr char TextMark = '=';
    }

    std::string SocketPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_runtime_dir(), SocketFolder, SocketName, nullptr);
        return path;
    }

    std::string EscapeText(std::string_view text)
    {
        std::string out(1, TextMark);
        out.reserve(text.size() + 1);
        for (const char c : text)
        {
            if (c == '\\')
            {
                out += "\\\\";
            }
            else if (c == '\n')
            {
                out += "\\n";
            }
            else
            {
                out += c;
            }
        }
        return out;
    }

    std::optional<std::string> UnescapeText(std::string_view field)
    {
        if (field.empty() || field.front() != TextMark)
        {
            return std::nullopt;
        }
        std::string out;
        out.reserve(field.size());
        for (size_t i = 1; i < field.size(); ++i)
        {
            if (field[i] != '\\')
            {
                out += field[i];
                continue;
            }
            if (++i >= field.size())
            {
                return std::nullopt;
            }
            if (field[i] == '\\')
            {
                out += '\\';
            }
            else if (field[i] == 'n')
            {
                out += '\n';
            }
            else
            {
                return std::nullopt;
            }
        }
        return out;
    }

    Fields EncodeHeader(const Message& message)
    {
        Fields fields{message.kind, std::to_string(message.body.size()), std::to_string(message.id), message.verb};
        fields.insert(fields.end(), message.args.begin(), message.args.end());
        return fields;
    }

    std::optional<Message> ParseHeader(const Fields& fields, size_t& bodyBytes)
    {
        if (fields.size() < HeaderFields || fields[0].empty() || fields[3].empty())
        {
            return std::nullopt;
        }
        char* end = nullptr;
        errno = 0;
        const unsigned long long body = std::strtoull(fields[1].c_str(), &end, 10);
        if (errno != 0 || end == fields[1].c_str() || *end != '\0' || fields[1][0] == '-' || body > MaxBodyBytes)
        {
            return std::nullopt;
        }
        end = nullptr;
        const unsigned long long id = std::strtoull(fields[2].c_str(), &end, 10);
        if (errno != 0 || end == fields[2].c_str() || *end != '\0' || fields[2][0] == '-')
        {
            return std::nullopt;
        }
        bodyBytes = static_cast<size_t>(body);
        Message message{fields[0], id, fields[3], Fields(fields.begin() + HeaderFields, fields.end()), {}};
        return message;
    }

    std::string EncodeMessage(const Message& message)
    {
        return EncodeFrame(EncodeHeader(message)) + message.body;
    }

    void FieldWriter::operator()(double& value)
    {
        char buffer[G_ASCII_DTOSTR_BUF_SIZE];
        out.push_back(g_ascii_dtostr(buffer, sizeof(buffer), std::isfinite(value) ? value : 0.0));
    }

    const std::string* FieldReader::Next()
    {
        if (!ok || at >= in.size())
        {
            ok = false;
            return nullptr;
        }
        return &in[at++];
    }

    bool FieldReader::Integer(long long& value)
    {
        const std::string* field = Next();
        if (field == nullptr)
        {
            return false;
        }
        char* end = nullptr;
        errno = 0;
        value = std::strtoll(field->c_str(), &end, 10);
        if (errno != 0 || field->empty() || *end != '\0')
        {
            ok = false;
            return false;
        }
        return true;
    }

    void FieldReader::operator()(std::string& text)
    {
        const std::string* field = Next();
        if (field == nullptr)
        {
            return;
        }
        std::optional<std::string> plain = UnescapeText(*field);
        if (!plain)
        {
            ok = false;
            return;
        }
        text = std::move(*plain);
    }

    void FieldReader::operator()(bool& on)
    {
        const std::string* field = Next();
        if (field == nullptr)
        {
            return;
        }
        if (*field != "0" && *field != "1")
        {
            ok = false;
            return;
        }
        on = *field == "1";
    }

    void FieldReader::operator()(double& value)
    {
        const std::string* field = Next();
        if (field == nullptr)
        {
            return;
        }
        char* end = nullptr;
        const double parsed = g_ascii_strtod(field->c_str(), &end);
        if (field->empty() || *end != '\0' || !std::isfinite(parsed))
        {
            ok = false;
            return;
        }
        value = parsed;
    }

    Fields PackTexts(std::vector<std::string> texts)
    {
        FieldWriter writer;
        VisitAll(writer, texts, texts.size());
        return std::move(writer.out);
    }

    std::optional<std::vector<std::string>> UnpackTexts(const Fields& fields, size_t from)
    {
        std::vector<std::string> texts;
        FieldReader reader{fields, from};
        VisitAll(reader, texts, MaxFrameFields);
        if (!reader.ok || reader.at != fields.size())
        {
            return std::nullopt;
        }
        return texts;
    }
}
