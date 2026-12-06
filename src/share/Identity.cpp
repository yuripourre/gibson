#include "Identity.h"

#include "Wire.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <cstdio>

namespace Gibson
{
    namespace
    {
        constexpr int FileMode = 0600;
        constexpr int FolderMode = 0700;
        constexpr int IdBytes = 32;
        constexpr const char* IdFile = "id";
        constexpr const char* OldCertificate = "cert.pem";
        constexpr const char* PemBegin = "-----BEGIN CERTIFICATE-----";
        constexpr const char* PemEnd = "-----END CERTIFICATE-----";

        std::string Trimmed(const char* text)
        {
            std::string value = text;
            while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' '))
            {
                value.pop_back();
            }
            return value;
        }

        std::string ReadId(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            if (!g_file_get_contents(path.c_str(), &contents, nullptr, nullptr))
            {
                return {};
            }
            const std::string id = Trimmed(contents);
            return ValidFingerprint(id) ? id : std::string();
        }

        // The id the certificate of an older Gibson stood for: the SHA-256 of its DER bytes.
        std::string IdOfOldCertificate(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            if (!g_file_get_contents(path.c_str(), &contents, nullptr, nullptr))
            {
                return {};
            }
            const std::string pem = contents;
            const size_t begin = pem.find(PemBegin);
            const size_t end = pem.find(PemEnd);
            if (begin == std::string::npos || end == std::string::npos || end < begin)
            {
                return {};
            }
            const std::string body = pem.substr(begin + std::char_traits<char>::length(PemBegin), end - begin - std::char_traits<char>::length(PemBegin));
            gsize length = 0;
            g_autofree guchar* der = g_base64_decode(body.c_str(), &length);
            if (der == nullptr || length == 0)
            {
                return {};
            }
            return Sha256Hex(std::string_view(reinterpret_cast<const char*>(der), length));
        }

        std::string RandomId()
        {
            std::string id;
            for (int i = 0; i < IdBytes; ++i)
            {
                char hex[3];
                std::snprintf(hex, sizeof(hex), "%02x", static_cast<unsigned>(g_random_int_range(0, 256)));
                id += hex;
            }
            return id;
        }
    }

    bool Identity::Load(const std::string& folder)
    {
        m_fingerprint = ReadId(folder + "/" + IdFile);
        return !m_fingerprint.empty();
    }

    bool Identity::LoadOrCreate(const std::string& folder)
    {
        g_mkdir_with_parents(folder.c_str(), FolderMode);
        const std::string path = folder + "/" + IdFile;
        m_fingerprint = ReadId(path);
        if (!m_fingerprint.empty())
        {
            return true;
        }
        std::string id = IdOfOldCertificate(folder + "/" + OldCertificate);
        if (id.empty())
        {
            id = RandomId();
        }
        const std::string text = id + "\n";
        if (!g_file_set_contents(path.c_str(), text.c_str(), static_cast<gssize>(text.size()), nullptr))
        {
            return false;
        }
        g_chmod(path.c_str(), FileMode);
        m_fingerprint = id;
        return true;
    }
}
