#include "Json.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace Gibson
{
    namespace
    {
        constexpr int MaxDepth = 64;
    }

    class JsonParser
    {
    public:
        explicit JsonParser(std::string_view text)
            : m_text{text}
        {
        }

        std::optional<JsonValue> Parse()
        {
            JsonValue value;
            SkipSpace();
            if (!ParseValue(value, 0))
            {
                return std::nullopt;
            }
            SkipSpace();
            // Nothing but whitespace may follow the one top-level value.
            return m_at == m_text.size() ? std::optional<JsonValue>{std::move(value)} : std::nullopt;
        }

    private:
        void SkipSpace()
        {
            while (m_at < m_text.size() && (m_text[m_at] == ' ' || m_text[m_at] == '\t' || m_text[m_at] == '\n' || m_text[m_at] == '\r'))
            {
                ++m_at;
            }
        }

        bool Literal(std::string_view word)
        {
            if (m_text.compare(m_at, word.size(), word) == 0)
            {
                m_at += word.size();
                return true;
            }
            return false;
        }

        bool ParseValue(JsonValue& out, int depth)
        {
            if (depth > MaxDepth || m_at >= m_text.size())
            {
                return false;
            }
            const char c = m_text[m_at];
            switch (c)
            {
            case '{':
                return ParseObject(out, depth);
            case '[':
                return ParseArray(out, depth);
            case '"':
                out.m_type = JsonValue::Type::String;
                return ParseString(out.m_string);
            case 't':
                out.m_type = JsonValue::Type::Bool;
                out.m_bool = true;
                return Literal("true");
            case 'f':
                out.m_type = JsonValue::Type::Bool;
                out.m_bool = false;
                return Literal("false");
            case 'n':
                out.m_type = JsonValue::Type::Null;
                return Literal("null");
            default:
                return ParseNumber(out);
            }
        }

        bool ParseString(std::string& out)
        {
            if (m_at >= m_text.size() || m_text[m_at] != '"')
            {
                return false;
            }
            ++m_at;
            while (m_at < m_text.size())
            {
                const char c = m_text[m_at++];
                if (c == '"')
                {
                    return true;
                }
                if (c == '\\')
                {
                    if (m_at >= m_text.size())
                    {
                        return false;
                    }
                    const char escaped = m_text[m_at++];
                    switch (escaped)
                    {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 't': out.push_back('\t'); break;
                    case 'r': out.push_back('\r'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'u':
                    {
                        if (!ParseUnicode(out))
                        {
                            return false;
                        }
                        break;
                    }
                    default:
                        return false;
                    }
                    continue;
                }
                // Control characters must be escaped in JSON.
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    return false;
                }
                out.push_back(c);
            }
            return false;
        }

        bool ParseUnicode(std::string& out)
        {
            if (m_at + 4 > m_text.size())
            {
                return false;
            }
            unsigned code = 0;
            for (int i = 0; i < 4; ++i)
            {
                const char h = m_text[m_at++];
                code <<= 4;
                if (h >= '0' && h <= '9')
                {
                    code |= static_cast<unsigned>(h - '0');
                }
                else if (h >= 'a' && h <= 'f')
                {
                    code |= static_cast<unsigned>(h - 'a' + 10);
                }
                else if (h >= 'A' && h <= 'F')
                {
                    code |= static_cast<unsigned>(h - 'A' + 10);
                }
                else
                {
                    return false;
                }
            }
            // UTF-8 for the basic plane; a surrogate half is written as the replacement char.
            if (code < 0x80)
            {
                out.push_back(static_cast<char>(code));
            }
            else if (code < 0x800)
            {
                out.push_back(static_cast<char>(0xc0 | (code >> 6)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
            }
            else if (code >= 0xd800 && code <= 0xdfff)
            {
                out += "\xef\xbf\xbd";
            }
            else
            {
                out.push_back(static_cast<char>(0xe0 | (code >> 12)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
            }
            return true;
        }

        bool ParseNumber(JsonValue& out)
        {
            const size_t start = m_at;
            if (m_at < m_text.size() && (m_text[m_at] == '-' || m_text[m_at] == '+'))
            {
                ++m_at;
            }
            bool any = false;
            while (m_at < m_text.size() && (std::isdigit(static_cast<unsigned char>(m_text[m_at])) || m_text[m_at] == '.' || m_text[m_at] == 'e' ||
                                               m_text[m_at] == 'E' || m_text[m_at] == '+' || m_text[m_at] == '-'))
            {
                any = true;
                ++m_at;
            }
            if (!any)
            {
                return false;
            }
            const std::string token(m_text.substr(start, m_at - start));
            char* end = nullptr;
            const double value = std::strtod(token.c_str(), &end);
            if (end != token.c_str() + token.size())
            {
                return false;
            }
            out.m_type = JsonValue::Type::Number;
            out.m_number = value;
            return true;
        }

        bool ParseArray(JsonValue& out, int depth)
        {
            out.m_type = JsonValue::Type::Array;
            ++m_at; // [
            SkipSpace();
            if (m_at < m_text.size() && m_text[m_at] == ']')
            {
                ++m_at;
                return true;
            }
            while (true)
            {
                JsonValue item;
                SkipSpace();
                if (!ParseValue(item, depth + 1))
                {
                    return false;
                }
                out.m_array.push_back(std::move(item));
                SkipSpace();
                if (m_at >= m_text.size())
                {
                    return false;
                }
                if (m_text[m_at] == ',')
                {
                    ++m_at;
                    continue;
                }
                if (m_text[m_at] == ']')
                {
                    ++m_at;
                    return true;
                }
                return false;
            }
        }

        bool ParseObject(JsonValue& out, int depth)
        {
            out.m_type = JsonValue::Type::Object;
            ++m_at; // {
            SkipSpace();
            if (m_at < m_text.size() && m_text[m_at] == '}')
            {
                ++m_at;
                return true;
            }
            while (true)
            {
                SkipSpace();
                std::string key;
                if (!ParseString(key))
                {
                    return false;
                }
                SkipSpace();
                if (m_at >= m_text.size() || m_text[m_at] != ':')
                {
                    return false;
                }
                ++m_at;
                JsonValue value;
                SkipSpace();
                if (!ParseValue(value, depth + 1))
                {
                    return false;
                }
                out.m_object.emplace_back(std::move(key), std::move(value));
                SkipSpace();
                if (m_at >= m_text.size())
                {
                    return false;
                }
                if (m_text[m_at] == ',')
                {
                    ++m_at;
                    continue;
                }
                if (m_text[m_at] == '}')
                {
                    ++m_at;
                    return true;
                }
                return false;
            }
        }

        std::string_view m_text;
        size_t m_at{0};
    };

    const JsonValue& JsonValue::Null()
    {
        static const JsonValue null;
        return null;
    }

    const JsonValue& JsonValue::operator[](std::string_view key) const
    {
        for (const auto& [name, value] : m_object)
        {
            if (name == key)
            {
                return value;
            }
        }
        return Null();
    }

    bool JsonValue::Has(std::string_view key) const
    {
        for (const auto& [name, value] : m_object)
        {
            (void)value;
            if (name == key)
            {
                return true;
            }
        }
        return false;
    }

    std::vector<std::string> JsonValue::AsStringList() const
    {
        std::vector<std::string> list;
        if (m_type == Type::String)
        {
            list.push_back(m_string);
        }
        else if (m_type == Type::Array)
        {
            for (const JsonValue& item : m_array)
            {
                if (item.m_type == Type::String)
                {
                    list.push_back(item.m_string);
                }
            }
        }
        return list;
    }

    std::optional<JsonValue> JsonValue::Parse(std::string_view text)
    {
        return JsonParser(text).Parse();
    }
}

namespace Gibson
{
    std::string JsonQuote(std::string_view text)
    {
        std::string out = "\"";
        for (const char c : text)
        {
            switch (c)
            {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    char buffer[8];
                    snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buffer;
                }
                else
                {
                    out += c;
                }
            }
        }
        out += '"';
        return out;
    }
}
