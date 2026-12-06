#include "WebCertificate.h"

#include "Text.h"
#include "Wire.h"

#include <glib/gstdio.h>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>

#include <memory>

namespace Gibson
{
    namespace
    {
        constexpr int ValiditySeconds = 20 * 365 * 24 * 60 * 60;
        constexpr int SerialBytes = 16;
        constexpr int FileMode = 0600;
        constexpr int FolderMode = 0700;
        constexpr const char* Curve = "P-256";

        template <typename T, void (*Free)(T*)>
        struct Deleter
        {
            void operator()(T* p) const { Free(p); }
        };
        using Key = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY, EVP_PKEY_free>>;
        using Cert = std::unique_ptr<X509, Deleter<X509, X509_free>>;
        using Mem = std::unique_ptr<BIO, int (*)(BIO*)>;

        std::string Drain(BIO* bio)
        {
            char* data = nullptr;
            const long length = BIO_get_mem_data(bio, &data);
            return std::string(data, static_cast<size_t>(length));
        }
    }

    WebCertificate::~WebCertificate()
    {
        g_clear_object(&m_certificate);
    }

    bool WebCertificate::Generate(std::string& certPem, std::string& keyPem)
    {
        Key key(EVP_EC_gen(Curve));
        Cert cert(X509_new());
        if (!key || !cert)
        {
            return false;
        }
        unsigned char serial[SerialBytes];
        if (RAND_bytes(serial, sizeof(serial)) != 1)
        {
            return false;
        }
        serial[0] &= 0x7f;
        BIGNUM* number = BN_bin2bn(serial, sizeof(serial), nullptr);
        ASN1_INTEGER* asn = BN_to_ASN1_INTEGER(number, X509_get_serialNumber(cert.get()));
        BN_free(number);
        if (asn == nullptr)
        {
            return false;
        }
        X509_set_version(cert.get(), 2);
        X509_gmtime_adj(X509_getm_notBefore(cert.get()), -60 * 60);
        X509_gmtime_adj(X509_getm_notAfter(cert.get()), ValiditySeconds);
        X509_set_pubkey(cert.get(), key.get());
        // OpenSSL 3 returns a mutable subject. OpenSSL 4 returns const for the same object.
        X509_NAME* name = const_cast<X509_NAME*>(X509_get_subject_name(cert.get()));
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("gibson"), -1, -1, 0);
        X509_set_issuer_name(cert.get(), name);
        if (X509_sign(cert.get(), key.get(), EVP_sha256()) == 0)
        {
            return false;
        }
        Mem certBio(BIO_new(BIO_s_mem()), BIO_free);
        Mem keyBio(BIO_new(BIO_s_mem()), BIO_free);
        if (PEM_write_bio_X509(certBio.get(), cert.get()) != 1 ||
            PEM_write_bio_PrivateKey(keyBio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr) != 1)
        {
            return false;
        }
        certPem = Drain(certBio.get());
        keyPem = Drain(keyBio.get());
        return true;
    }

    std::string WebCertificate::FingerprintOf(GTlsCertificate* certificate)
    {
        g_autoptr(GByteArray) der = nullptr;
        g_object_get(certificate, "certificate", &der, nullptr);
        if (der == nullptr)
        {
            return {};
        }
        return Sha256Hex(std::string_view(reinterpret_cast<const char*>(der->data), der->len));
    }

    bool WebCertificate::Load(const std::string& folder)
    {
        const std::string certPath = folder + "/cert.pem";
        const std::string keyPath = folder + "/key.pem";
        g_clear_object(&m_certificate);
        m_certificate = g_tls_certificate_new_from_files(certPath.c_str(), keyPath.c_str(), nullptr);
        if (m_certificate == nullptr)
        {
            return false;
        }
        m_fingerprint = FingerprintOf(m_certificate);
        return ValidFingerprint(m_fingerprint);
    }

    bool WebCertificate::LoadOrCreate(const std::string& folder)
    {
        g_mkdir_with_parents(folder.c_str(), FolderMode);
        const std::string certPath = folder + "/cert.pem";
        const std::string keyPath = folder + "/key.pem";
        g_clear_object(&m_certificate);
        m_certificate = g_tls_certificate_new_from_files(certPath.c_str(), keyPath.c_str(), nullptr);
        if (m_certificate == nullptr)
        {
            std::string certPem, keyPem;
            if (!Generate(certPem, keyPem))
            {
                return false;
            }
            // The key first, so a half-written pair never looks complete.
            if (!g_file_set_contents(keyPath.c_str(), keyPem.c_str(), static_cast<gssize>(keyPem.size()), nullptr))
            {
                return false;
            }
            g_chmod(keyPath.c_str(), FileMode);
            if (!g_file_set_contents(certPath.c_str(), certPem.c_str(), static_cast<gssize>(certPem.size()), nullptr))
            {
                return false;
            }
            g_chmod(certPath.c_str(), FileMode);
            m_certificate = g_tls_certificate_new_from_files(certPath.c_str(), keyPath.c_str(), nullptr);
        }
        if (m_certificate == nullptr)
        {
            return false;
        }
        m_fingerprint = FingerprintOf(m_certificate);
        return ValidFingerprint(m_fingerprint);
    }
}
