#pragma once

// This machine's identity: a self-signed certificate and key, made on first
// run. A machine is known by the SHA-256 of its certificate.

#include <gio/gio.h>

#include <string>

namespace Gibson
{
    class Identity
    {
    public:
        Identity() = default;
        ~Identity();
        Identity(const Identity&) = delete;
        Identity& operator=(const Identity&) = delete;

        // Loads `folder`/cert.pem and key.pem, making them (mode 0600) when
        // missing or unreadable. False when that cannot be done.
        bool LoadOrCreate(const std::string& folder);
        // Loads them, never making new ones (for a program that speaks as the Gibson that owns them).
        bool Load(const std::string& folder);

        GTlsCertificate* Certificate() const { return m_certificate; }
        const std::string& Fingerprint() const { return m_fingerprint; }

        // The fingerprint of a certificate (hex SHA-256 of its DER form).
        static std::string FingerprintOf(GTlsCertificate* certificate);
        // A fresh certificate and key as PEM; false on failure.
        static bool Generate(std::string& certPem, std::string& keyPem);

    private:
        GTlsCertificate* m_certificate{};
        std::string m_fingerprint;
    };
}
