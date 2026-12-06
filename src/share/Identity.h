#pragma once

// This machine's identity: a random 256-bit id, made on first run. It only
// tells machines apart (a door, a name in peers.ini); it proves nothing.
// Who may connect is up to SSH: a computer is reached by logging in to it.

#include <string>
#include <utility>

namespace Gibson
{
    class Identity
    {
    public:
        // Loads `folder`/id, making it (mode 0600) when missing. A computer that
        // was made before SSH carried a certificate keeps the id that certificate
        // gave it (the SHA-256 of its DER form), so the others still know it.
        // False when that cannot be done.
        bool LoadOrCreate(const std::string& folder);
        // Loads it, never making a new one (for a program that speaks as the Gibson that owns it).
        bool Load(const std::string& folder);

        const std::string& Fingerprint() const { return m_fingerprint; }

        // What this computer says of itself when a connection begins: the name its door shows
        // and the account Gibson runs as (what the other logs in as). Set by the service;
        // a program that only borrows the id (gibson-gen) says neither.
        void Describe(std::string name, std::string user)
        {
            m_name = std::move(name);
            m_user = std::move(user);
        }
        const std::string& Name() const { return m_name; }
        const std::string& User() const { return m_user; }

    private:
        std::string m_fingerprint;
        std::string m_name;
        std::string m_user;
    };
}
