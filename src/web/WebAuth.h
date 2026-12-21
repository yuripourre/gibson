#pragma once

// Who may use the terminal page: a PIN shown in Gibson, or the long key in its QR
// code, traded for a cookie. Kept in a file (Persist), they are the same whether the
// desktop or the service serves the page, and after a restart.

#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

namespace Gibson
{
    // Wrong PINs from one address, and from anywhere, before logging in with a PIN is
    // refused for a while. The key is never refused: anyone on the network can use up
    // the PINs' tries, but nobody can guess a key, so the QR code always works.
    constexpr int MaxFailuresPerAddress = 5;
    constexpr int MaxFailuresInAll = 20;
    constexpr int64_t FailureWindowSeconds = 300;
    // The key's length in digits (some 133 bits), so the page sends it as it sends a PIN.
    constexpr size_t LoginKeyDigits = 40;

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

        // From now on the PIN, the key and the sessions are those of the file at `path`
        // (0600), which is made from these when there is none or it does not hold them.
        // Call before serving. False when it cannot be written.
        bool Persist(const std::string& path);

        const std::string& Pin() const { return m_pin; }
        // The key for the QR code's link: LoginKeyDigits random digits.
        const std::string& Key() const { return m_key; }
        // The PIN as shown: "1234-5678".
        std::string PinText() const;

        // Checks a PIN typed by `address` at `now` (seconds), or the key. On success
        // `token` is a new session token for the cookie.
        LoginResult Login(const std::string& address, std::string_view pin, int64_t now, std::string& token);
        bool Valid(std::string_view token) const;

        static std::string RandomHex(size_t bytes);

    private:
        // A new session token in `token`, letting go of the oldest when full (m_mutex held).
        void NewToken(std::string& token);
        // The file written again, when there is one (m_mutex held).
        bool Save() const;

        std::string m_pin;
        std::string m_key;
        std::string m_path;
        mutable std::mutex m_mutex;
        std::set<std::string> m_tokens;
        std::deque<std::string> m_tokenOrder; // oldest first, to let go of when full
        std::map<std::string, std::deque<int64_t>> m_failures;
        std::deque<int64_t> m_allFailures;
    };
}
