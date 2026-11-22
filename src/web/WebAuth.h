#pragma once

// Who may use the terminal page: a PIN shown in Gibson, traded for a cookie.

#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

namespace Gibson
{
    // Wrong PINs from one address, and from anywhere, before logging in is refused for a while.
    constexpr int MaxFailuresPerAddress = 5;
    constexpr int MaxFailuresInAll = 20;
    constexpr int64_t FailureWindowSeconds = 300;

    enum class LoginResult
    {
        Ok,
        Wrong,
        Locked,
    };

    class WebAuth
    {
    public:
        // `pin` is digits; a fresh random one is made when empty.
        explicit WebAuth(std::string pin = {});

        const std::string& Pin() const { return m_pin; }
        // The PIN as shown: "1234-5678".
        std::string PinText() const;

        // Checks a PIN typed by `address` at `now` (seconds). On success `token` is a
        // new session token for the cookie.
        LoginResult Login(const std::string& address, std::string_view pin, int64_t now, std::string& token);
        bool Valid(std::string_view token) const;

        static std::string RandomHex(size_t bytes);

    private:
        std::string m_pin;
        mutable std::mutex m_mutex;
        std::set<std::string> m_tokens;
        std::deque<std::string> m_tokenOrder; // oldest first, to let go of when full
        std::map<std::string, std::deque<int64_t>> m_failures;
        std::deque<int64_t> m_allFailures;
    };
}
