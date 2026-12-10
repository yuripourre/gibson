#pragma once

// A small JSON reader for the files Gibson loads but does not compile (the
// security checks and the device inventory). Enough to read objects, arrays,
// strings, numbers, booleans and null; it parses, it does not write. Kept
// hand-rolled and dependency-free, like Gibson's other parsers.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    class JsonValue
    {
    public:
        enum class Type
        {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object,
        };

        JsonValue() = default;

        Type type() const { return m_type; }
        bool IsObject() const { return m_type == Type::Object; }
        bool IsArray() const { return m_type == Type::Array; }
        bool IsString() const { return m_type == Type::String; }

        // Scalars, with a fallback when the value is of another type.
        bool AsBool(bool fallback = false) const { return m_type == Type::Bool ? m_bool : fallback; }
        double AsNumber(double fallback = 0) const { return m_type == Type::Number ? m_number : fallback; }
        const std::string& AsString() const { return m_string; }

        // An object's member, or null when there is none / this is no object.
        const JsonValue& operator[](std::string_view key) const;
        bool Has(std::string_view key) const;
        // An array's items (empty for a non-array).
        const std::vector<JsonValue>& Items() const { return m_array; }
        // An object's members, in file order.
        const std::vector<std::pair<std::string, JsonValue>>& Members() const { return m_object; }

        // A string, or an array of strings, as a list (a lone string becomes one
        // item): the shape the check files use for "one or many".
        std::vector<std::string> AsStringList() const;

        // Parses `text`; nullopt when it is not valid JSON.
        static std::optional<JsonValue> Parse(std::string_view text);

    private:
        static const JsonValue& Null();

        Type m_type{Type::Null};
        bool m_bool{};
        double m_number{};
        std::string m_string;
        std::vector<JsonValue> m_array;
        std::vector<std::pair<std::string, JsonValue>> m_object;

        friend class JsonParser;
    };

    // `text` as a JSON string, quotes included: control characters are escaped,
    // bytes of 0x80 and up are passed through.
    std::string JsonQuote(std::string_view text);
}
