#include "WebAuth.h"

#include <glib.h>
#include <sys/random.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <sstream>

namespace Gibson
{
    namespace
    {
        constexpr size_t PinDigits = 8;
        constexpr size_t TokenBytes = 32;
        constexpr size_t MaxTokens = 64;

        void Fill(void* out, size_t size)
        {
            auto* bytes = static_cast<unsigned char*>(out);
            size_t done = 0;
            while (done < size)
            {
                const ssize_t got = getrandom(bytes + done, size - done, 0);
                if (got > 0)
                {
                    done += static_cast<size_t>(got);
                }
            }
        }

        std::string OnlyDigits(std::string_view text)
        {
            std::string out;
            for (const char c : text)
            {
                if (c >= '0' && c <= '9')
                {
                    out.push_back(c);
                }
            }
            return out;
        }

        // Compares without stopping at the first difference.
        bool SameText(std::string_view a, std::string_view b)
        {
            unsigned char diff = a.size() == b.size() ? 0 : 1;
            for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
            {
                diff |= static_cast<unsigned char>(a[i] ^ b[i]);
            }
            return diff == 0;
        }

        // `count` random digits, each equally likely (rejection sampling).
        std::string RandomDigits(size_t count)
        {
            std::string out;
            while (out.size() < count)
            {
                unsigned char byte = 0;
                Fill(&byte, 1);
                if (byte < 250)
                {
                    out.push_back(static_cast<char>('0' + byte % 10));
                }
            }
            return out;
        }

        void Trim(std::deque<int64_t>& times, int64_t now)
        {
            while (!times.empty() && now - times.front() >= FailureWindowSeconds)
            {
                times.pop_front();
            }
        }
    }

    WebAuth::WebAuth(std::string pin)
        : m_pin{OnlyDigits(pin)}
        , m_key{RandomDigits(LoginKeyDigits)}
    {
        if (m_pin.size() < PinDigits)
        {
            m_pin += RandomDigits(PinDigits - m_pin.size());
        }
    }

    bool WebAuth::Persist(const std::string& path)
    {
        std::lock_guard lock{m_mutex};
        m_path = path;
        g_autofree char* text = nullptr;
        if (g_file_get_contents(path.c_str(), &text, nullptr, nullptr))
        {
            std::string pin, key;
            std::deque<std::string> tokens;
            std::istringstream lines{text};
            for (std::string name, value; lines >> name >> value;)
            {
                if (name == "pin")
                {
                    pin = value;
                }
                else if (name == "key")
                {
                    key = value;
                }
                else if (name == "session" && value.size() == 2 * TokenBytes && tokens.size() < MaxTokens)
                {
                    tokens.push_back(value);
                }
            }
            if (pin.size() == PinDigits && OnlyDigits(pin) == pin && key.size() == LoginKeyDigits && OnlyDigits(key) == key)
            {
                m_pin = pin;
                m_key = key;
                m_tokens = {tokens.begin(), tokens.end()};
                m_tokenOrder = std::move(tokens);
                return true;
            }
        }
        return Save();
    }

    bool WebAuth::Save() const
    {
        if (m_path.empty())
        {
            return false;
        }
        std::string text = "pin " + m_pin + "\nkey " + m_key + "\n";
        for (const std::string& token : m_tokenOrder)
        {
            text += "session " + token + "\n";
        }
        return g_file_set_contents_full(
            m_path.c_str(), text.data(), static_cast<gssize>(text.size()), G_FILE_SET_CONTENTS_CONSISTENT, 0600, nullptr);
    }

    std::string WebAuth::PinText() const
    {
        return m_pin.substr(0, 4) + "-" + m_pin.substr(4);
    }

    std::string WebAuth::RandomHex(size_t bytes)
    {
        std::string raw(bytes, '\0');
        Fill(raw.data(), bytes);
        static const char digits[] = "0123456789abcdef";
        std::string out;
        for (const char c : raw)
        {
            out.push_back(digits[static_cast<unsigned char>(c) >> 4]);
            out.push_back(digits[static_cast<unsigned char>(c) & 0xF]);
        }
        return out;
    }

    LoginResult WebAuth::Login(const std::string& address, std::string_view pin, int64_t now, std::string& token)
    {
        std::lock_guard lock{m_mutex};
        const std::string digits = OnlyDigits(pin);
        if (digits.size() == LoginKeyDigits)
        {
            // The key: too long to guess, so no tries are counted or refused.
            if (!SameText(digits, m_key))
            {
                return LoginResult::Wrong;
            }
            NewToken(token);
            return LoginResult::Ok;
        }
        // Addresses whose wrong PINs have all aged out are forgotten, so the table
        // stays as small as the last few minutes of guessing.
        for (auto it = m_failures.begin(); it != m_failures.end();)
        {
            Trim(it->second, now);
            it = it->second.empty() ? m_failures.erase(it) : std::next(it);
        }
        Trim(m_allFailures, now);
        auto& mine = m_failures[address];
        if (static_cast<int>(mine.size()) >= MaxFailuresPerAddress || static_cast<int>(m_allFailures.size()) >= MaxFailuresInAll)
        {
            return LoginResult::Locked;
        }
        if (!SameText(digits, m_pin))
        {
            mine.push_back(now);
            m_allFailures.push_back(now);
            return LoginResult::Wrong;
        }
        NewToken(token);
        return LoginResult::Ok;
    }

    void WebAuth::NewToken(std::string& token)
    {
        if (m_tokens.size() >= MaxTokens)
        {
            m_tokens.erase(m_tokenOrder.front());
            m_tokenOrder.pop_front();
        }
        token = RandomHex(TokenBytes);
        m_tokens.insert(token);
        m_tokenOrder.push_back(token);
        Save();
    }

    bool WebAuth::Valid(std::string_view token) const
    {
        std::lock_guard lock{m_mutex};
        return !token.empty() && m_tokens.count(std::string(token)) > 0;
    }
}
