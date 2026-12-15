#include "ShareUri.h"

#include "Generation.h"
#include "Peer.h"
#include "SharedCommands.h"
#include "Wire.h"

#include <glib.h>

#include <algorithm>
#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr char Slash = '/';

        std::string Encode(const std::string& segment)
        {
            g_autofree char* escaped = g_uri_escape_string(segment.c_str(), nullptr, FALSE);
            return escaped;
        }
    }

    bool IsShareUri(const std::string& uri)
    {
        return g_str_has_prefix(uri.c_str(), ShareScheme);
    }

    bool IsRunUri(const std::string& uri)
    {
        return g_str_has_prefix(uri.c_str(), RunScheme);
    }

    std::optional<RunRef> ParseRunUri(const std::string& uri)
    {
        if (!IsRunUri(uri))
        {
            return std::nullopt;
        }
        const std::string rest = uri.substr(std::strlen(RunScheme));
        const size_t slash = rest.find(Slash);
        if (slash == std::string::npos)
        {
            return std::nullopt;
        }
        RunRef ref{rest.substr(0, slash), rest.substr(slash + 1)};
        if (!ValidPeerId(ref.fingerprint) || !ValidCommandId(ref.id))
        {
            return std::nullopt;
        }
        return ref;
    }

    bool IsWorkerUri(const std::string& uri)
    {
        return g_str_has_prefix(uri.c_str(), WorkerScheme);
    }

    std::optional<WorkerRef> ParseWorkerUri(const std::string& uri)
    {
        if (!IsWorkerUri(uri))
        {
            return std::nullopt;
        }
        const std::string rest = uri.substr(std::strlen(WorkerScheme));
        const size_t slash = rest.find(Slash);
        if (slash == std::string::npos)
        {
            return std::nullopt;
        }
        WorkerRef ref{rest.substr(0, slash), rest.substr(slash + 1), {}};
        if (const size_t second = ref.worker.find(Slash); second != std::string::npos)
        {
            ref.figure = ref.worker.substr(second + 1);
            ref.worker.resize(second);
            constexpr size_t MaxFigureChars = 40;
            const bool plain = std::all_of(ref.figure.begin(), ref.figure.end(), [](char c) { return g_ascii_islower(c) || g_ascii_isdigit(c) || c == '-'; });
            if (ref.figure.empty() || ref.figure.size() > MaxFigureChars || !plain)
            {
                return std::nullopt;
            }
        }
        if (!ValidPeerId(ref.fingerprint) || !ValidGenWorkerName(ref.worker))
        {
            return std::nullopt;
        }
        return ref;
    }

    bool IsJobUri(const std::string& uri)
    {
        return g_str_has_prefix(uri.c_str(), JobScheme);
    }

    std::optional<JobRef> ParseJobUri(const std::string& uri)
    {
        if (!IsJobUri(uri))
        {
            return std::nullopt;
        }
        const std::string rest = uri.substr(std::strlen(JobScheme));
        const size_t slash = rest.find(Slash);
        if (slash == std::string::npos)
        {
            return std::nullopt;
        }
        JobRef ref{rest.substr(0, slash), rest.substr(slash + 1)};
        if (!ValidPeerId(ref.fingerprint) || !ValidGenJobId(ref.id))
        {
            return std::nullopt;
        }
        return ref;
    }

    std::string MakeJobUri(const std::string& fingerprint, const std::string& id)
    {
        return std::string(JobScheme) + fingerprint + Slash + id;
    }

    std::string MakeRunUri(const std::string& fingerprint, const std::string& id)
    {
        return RunScheme + fingerprint + Slash + id;
    }

    std::vector<std::string> ShareSegments(const std::string& path)
    {
        std::vector<std::string> segments;
        size_t start = 0;
        while (start <= path.size())
        {
            const size_t end = path.find(Slash, start);
            const std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!part.empty())
            {
                g_autofree char* decoded = g_uri_unescape_string(part.c_str(), nullptr);
                segments.push_back(decoded ? decoded : part);
            }
            if (end == std::string::npos)
            {
                break;
            }
            start = end + 1;
        }
        return segments;
    }

    std::optional<ShareRef> ParseShareUri(const std::string& uri)
    {
        if (!IsShareUri(uri))
        {
            return std::nullopt;
        }
        const std::string rest = uri.substr(std::strlen(ShareScheme));
        const size_t slash = rest.find(Slash);
        ShareRef ref;
        ref.fingerprint = rest.substr(0, slash);
        if (!ValidPeerId(ref.fingerprint))
        {
            return std::nullopt;
        }
        if (slash != std::string::npos)
        {
            for (const std::string& segment : ShareSegments(rest.substr(slash + 1)))
            {
                if (segment == "." || segment == ".." || segment.find(Slash) != std::string::npos || segment.find('\0') != std::string::npos)
                {
                    return std::nullopt;
                }
                ref.path += ref.path.empty() ? segment : Slash + segment;
            }
        }
        return ref;
    }

    std::string MakeShareUri(const std::string& fingerprint, const std::string& path)
    {
        std::string uri = ShareScheme + fingerprint + Slash;
        bool first = true;
        for (const std::string& segment : ShareSegments(path))
        {
            uri += (first ? "" : "/") + Encode(segment);
            first = false;
        }
        return uri;
    }

    std::string ShareChildUri(const std::string& parentUri, const std::string& name)
    {
        const auto parent = ParseShareUri(parentUri);
        if (!parent)
        {
            return {};
        }
        return MakeShareUri(parent->fingerprint, parent->path.empty() ? name : parent->path + Slash + name);
    }

    bool IsShowUri(const std::string& uri)
    {
        return g_str_has_prefix(uri.c_str(), ShowScheme);
    }

    std::optional<std::string> ParseShowUri(const std::string& uri)
    {
        if (!IsShowUri(uri))
        {
            return std::nullopt;
        }
        const std::string fingerprint = uri.substr(std::strlen(ShowScheme));
        if (!ValidPeerId(fingerprint))
        {
            return std::nullopt;
        }
        return fingerprint;
    }

    std::string MakeShowUri(const std::string& fingerprint)
    {
        return std::string(ShowScheme) + fingerprint;
    }

    std::string ShareParentUri(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        if (!ref)
        {
            return {};
        }
        const size_t slash = ref->path.rfind(Slash);
        return MakeShareUri(ref->fingerprint, slash == std::string::npos ? std::string() : ref->path.substr(0, slash));
    }

    std::string SftpRootUri(const std::string& address, uint16_t port, const std::string& user)
    {
        if (address.empty() || port == 0 || !ValidDialAddress(address))
        {
            return {};
        }
        std::string uri = "sftp://";
        if (!user.empty())
        {
            if (!ValidSshAccount(user))
            {
                return {};
            }
            uri += Encode(user);
            uri += '@';
        }
        if (address.find(':') != std::string::npos)
        {
            uri += '[';
            uri += address;
            uri += ']';
        }
        else
        {
            uri += address;
        }
        if (port != SshPort)
        {
            uri += ':';
            uri += std::to_string(port);
        }
        uri += '/';
        return uri;
    }
}
