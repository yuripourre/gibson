#include "Wire.h"

#include "Names.h"
#include "Net.h"
#include "VideoParsers.h"

#include <glib.h>
#include <openssl/rand.h>

#include <algorithm>
#include <cstdio>

namespace Gibson
{
    namespace
    {
        constexpr const char* BeaconMagic = "GIBSON";
        constexpr char QueryFlag = 'q';
        constexpr char GoodbyeFlag = 'g';
        constexpr char AsleepFlag = 's';
        constexpr int PairingDigits = 6;
        constexpr unsigned PairingModulus = 1000000;
        constexpr size_t HeaderBytes = 4;
        // Long enough that making a certificate whose fingerprint starts the same takes
        // real work (2^32 tries), since it is what tells two doors of one name apart.
        constexpr size_t ShortFingerprintChars = 8;
        constexpr int ByteBits = 8;
        constexpr int PortBase = 10;

        std::string Join(const Fields& fields)
        {
            std::string out;
            for (size_t i = 0; i < fields.size(); ++i)
            {
                if (i > 0)
                {
                    out += '\n';
                }
                out += fields[i];
            }
            return out;
        }
    }

    bool ValidFingerprint(std::string_view fingerprint)
    {
        return fingerprint.size() == FingerprintChars &&
               std::all_of(fingerprint.begin(), fingerprint.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    std::string ShortFingerprint(std::string_view fingerprint)
    {
        return std::string(fingerprint.substr(0, ShortFingerprintChars));
    }

    std::string Sha256Hex(std::string_view bytes)
    {
        g_autofree char* hex = g_compute_checksum_for_data(G_CHECKSUM_SHA256, reinterpret_cast<const guchar*>(bytes.data()), bytes.size());
        return hex;
    }

    std::string PairingCode(const std::string& askerFingerprint, const std::string& answererFingerprint, const std::string& askerNonce,
        const std::string& answererNonce)
    {
        const std::string digest =
            Sha256Hex("gibson-pair-2\n" + askerFingerprint + "\n" + answererFingerprint + "\n" + askerNonce + "\n" + answererNonce);
        // Eight hex digits is plenty for a number below a million.
        const unsigned long value = std::stoul(digest.substr(0, 8), nullptr, 16);
        char text[16];
        std::snprintf(text, sizeof(text), "%0*lu", PairingDigits, value % PairingModulus);
        return text;
    }

    std::string PairingNonce()
    {
        unsigned char bytes[PairingNonceChars / 2];
        if (RAND_bytes(bytes, sizeof bytes) != 1)
        {
            return {};
        }
        static const char digits[] = "0123456789abcdef";
        std::string out;
        for (const unsigned char byte : bytes)
        {
            out.push_back(digits[byte >> 4]);
            out.push_back(digits[byte & 0xF]);
        }
        return out;
    }

    std::string PairingCommit(const std::string& nonce)
    {
        return Sha256Hex("gibson-pair-commit\n" + nonce);
    }

    bool ValidPairingHex(std::string_view text)
    {
        return text.size() == PairingNonceChars && text.find_first_not_of("0123456789abcdef") == std::string_view::npos;
    }

    namespace
    {
        constexpr int MaxCores = 4096;
        constexpr int MaxPercent = 100;
        constexpr double MaxBytes = 1e18;
        constexpr size_t StatsHeaderFields = 5;
        constexpr size_t DiskFields = 3;
        constexpr size_t MaxDiskName = 48;
        // After the disks: SVC <n> then a port and its flags n times.
        constexpr const char* PortsTrailer = "SVC";
        // What older senders said about Ollama: OLLAMA <0 absent|1 installed|2 running>.
        constexpr const char* LegacyOllamaTrailer = "OLLAMA";
        constexpr uint16_t LegacyOllamaPort = 11434;
        constexpr unsigned long MaxFlags = PortListening | PortExposed | PortInstalled;

        bool ParseNumber(const std::string& text, unsigned long limit, unsigned long& value)
        {
            char* end = nullptr;
            value = std::strtoul(text.c_str(), &end, 10);
            return end != text.c_str() && *end == '\0' && text[0] != '-' && value <= limit;
        }

        // Takes a trailing ports trailer off `body` into `ports`; false when there is none.
        bool TakePortsTrailer(Fields& body, std::vector<PeerPort>& ports)
        {
            // From the end, the nearest "SVC <n>" whose count fits what follows it.
            for (size_t at = body.size(); at-- > StatsHeaderFields;)
            {
                unsigned long count = 0;
                if (body[at] != PortsTrailer || at + 1 >= body.size() || !ParseNumber(body[at + 1], MaxPeerPorts, count) ||
                    body.size() - at != 2 + 2 * count)
                {
                    continue;
                }
                std::vector<PeerPort> found;
                for (size_t i = 0; i < count; ++i)
                {
                    unsigned long port = 0;
                    unsigned long flags = 0;
                    if (!ParseNumber(body[at + 2 + 2 * i], 65535, port) || port == 0 || !ParseNumber(body[at + 3 + 2 * i], MaxFlags, flags))
                    {
                        return false;
                    }
                    found.push_back({static_cast<uint16_t>(port), static_cast<uint8_t>(flags)});
                }
                std::sort(found.begin(), found.end(), [](const PeerPort& a, const PeerPort& b) { return a.port < b.port; });
                ports = std::move(found);
                body.resize(at);
                return true;
            }
            return false;
        }

        bool TakeLegacyOllama(Fields& body, std::vector<PeerPort>& ports)
        {
            unsigned long flag = 0;
            if (body.size() < StatsHeaderFields + 2 || body[body.size() - 2] != LegacyOllamaTrailer || !ParseNumber(body.back(), 2, flag))
            {
                return false;
            }
            body.resize(body.size() - 2);
            if (flag > 0)
            {
                ports.push_back({LegacyOllamaPort, static_cast<uint8_t>(flag == 2 ? PortListening : PortInstalled)});
            }
            return true;
        }

        std::string Count(double value)
        {
            return std::to_string(static_cast<unsigned long long>(value < 0 ? 0 : value));
        }

        double ClampedBytes(const std::string& text)
        {
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            if (end == text.c_str() || !(value >= 0))
            {
                return 0;
            }
            return value > MaxBytes ? MaxBytes : value;
        }
    }

    Fields EncodeStats(const PeerStats& stats)
    {
        Fields fields{"STATS", std::to_string(stats.cpuPercent), std::to_string(stats.cores), Count(stats.memUsed), Count(stats.memTotal)};
        for (size_t i = 0; i < stats.disks.size() && i < MaxPeerDisks; ++i)
        {
            fields.push_back(SanitizeText(stats.disks[i].name, MaxDiskName));
            fields.push_back(Count(stats.disks[i].used));
            fields.push_back(Count(stats.disks[i].total));
        }
        // Each GPU as a "vram <model>" triple, in reverse order so the biggest card
        // with VRAM is last: an older Gibson keeps only the last one it reads.
        const size_t gpus = std::min(stats.gpus.size(), MaxGpus);
        for (size_t i = gpus; i-- > 0;)
        {
            const VideoMemory& gpu = stats.gpus[i];
            if (gpu.total > 0)
            {
                fields.push_back(SanitizeText(VramStatsDiskName(gpu.name, gpu.shared), MaxDiskName));
                fields.push_back(Count(gpu.used));
                fields.push_back(Count(gpu.total));
            }
        }
        if (!stats.ports.empty())
        {
            const size_t count = std::min(stats.ports.size(), MaxPeerPorts);
            fields.push_back(PortsTrailer);
            fields.push_back(std::to_string(count));
            for (size_t i = 0; i < count; ++i)
            {
                fields.push_back(std::to_string(stats.ports[i].port));
                fields.push_back(std::to_string(stats.ports[i].flags));
            }
        }
        return fields;
    }

    std::optional<PeerStats> ParseStats(const Fields& fields)
    {
        Fields body = fields;
        std::vector<PeerPort> ports;
        if (!TakePortsTrailer(body, ports))
        {
            TakeLegacyOllama(body, ports);
        }
        if (body.size() < StatsHeaderFields || body[0] != "STATS" || (body.size() - StatsHeaderFields) % DiskFields != 0)
        {
            return std::nullopt;
        }
        PeerStats stats;
        // Clamped as doubles first: a number past int's range is undefined to convert.
        stats.cpuPercent = static_cast<int>(std::clamp(ClampedBytes(body[1]), 0.0, static_cast<double>(MaxPercent)));
        stats.cores = static_cast<int>(std::clamp(ClampedBytes(body[2]), 0.0, static_cast<double>(MaxCores)));
        stats.memTotal = ClampedBytes(body[4]);
        stats.memUsed = std::min(ClampedBytes(body[3]), stats.memTotal);
        // Every triple is read, so the GPUs after a full list of disks are not lost.
        for (size_t i = StatsHeaderFields; i + DiskFields <= body.size(); i += DiskFields)
        {
            const std::string name = SanitizeText(body[i], MaxDiskName);
            const double total = ClampedBytes(body[i + 2]);
            const double used = std::min(ClampedBytes(body[i + 1]), total);
            if (IsVramStatsDiskName(name))
            {
                if (total > 0 && stats.gpus.size() < MaxGpus)
                {
                    stats.gpus.push_back({VramModelFromStatsDiskName(name), used, total, IsSharedVramStatsDiskName(name)});
                }
                continue;
            }
            if (stats.disks.size() < MaxPeerDisks)
            {
                stats.disks.push_back({name, used, total});
            }
        }
        std::stable_sort(stats.gpus.begin(), stats.gpus.end(), BeforeInGpuOrder);
        stats.ports = std::move(ports);
        stats.known = true;
        return stats;
    }

    namespace
    {
        constexpr const char* PortNamesVerb = "PORTNAMES";
        constexpr size_t PortNameFields = 3;
        constexpr size_t MaxPortNameBytes = 32;

        // Empty stays empty (SanitizeText would make it "?").
        std::string PortNameText(std::string_view text)
        {
            return text.empty() ? std::string{} : SanitizeText(text, MaxPortNameBytes);
        }
    }

    Fields EncodeWebPort(uint16_t port)
    {
        return {"WEBPORT", std::to_string(port)};
    }

    Fields EncodeCpuTemp(int celsius)
    {
        return {"CPUTEMP", std::to_string(std::clamp(celsius, 0, MaxCpuCelsius))};
    }

    namespace
    {
        // An interface's name: Windows aliases ("Wi-Fi 2", "Ethernet") can be long.
        constexpr size_t MaxLinkNameBytes = 64;
    }

    Fields EncodeNetLinks(const std::vector<PeerLink>& links)
    {
        const size_t count = std::min(links.size(), MaxPeerLinks);
        Fields fields{"NETLINKS", std::to_string(count)};
        for (size_t i = 0; i < count; ++i)
        {
            const PeerLink& link = links[i];
            const bool knownKind = link.kind == 'w' || link.kind == 'e' || link.kind == 'v';
            fields.push_back(SanitizeText(link.name, MaxLinkNameBytes));
            fields.push_back(ParseIpv4(link.address) != 0 ? link.address : std::string("-"));
            fields.push_back(std::string(1, knownKind ? link.kind : 'e'));
            fields.push_back(link.up ? "1" : "0");
        }
        return fields;
    }

    std::optional<std::vector<PeerLink>> ParseNetLinks(const Fields& fields)
    {
        unsigned long count = 0;
        if (fields.size() < 2 || fields[0] != "NETLINKS" || !ParseNumber(fields[1], MaxPeerLinks, count) || fields.size() != 2 + count * 4)
        {
            return std::nullopt;
        }
        std::vector<PeerLink> links;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t at = 2 + i * 4;
            const std::string& address = fields[at + 1];
            const std::string& kind = fields[at + 2];
            const std::string& up = fields[at + 3];
            if (kind.size() != 1 || std::string_view("wev").find(kind[0]) == std::string_view::npos || (up != "0" && up != "1") ||
                (address != "-" && ParseIpv4(address) == 0))
            {
                return std::nullopt;
            }
            links.push_back({SanitizeText(fields[at], MaxLinkNameBytes), address == "-" ? std::string() : address, kind[0], up == "1"});
        }
        return links;
    }

    std::optional<int> ParseCpuTemp(const Fields& fields)
    {
        unsigned long celsius = 0;
        if (fields.size() != 2 || fields[0] != "CPUTEMP" || !ParseNumber(fields[1], MaxCpuCelsius, celsius))
        {
            return std::nullopt;
        }
        return static_cast<int>(celsius);
    }

    std::optional<uint16_t> ParseWebPort(const Fields& fields)
    {
        unsigned long port = 0;
        if (fields.size() != 2 || fields[0] != "WEBPORT" || !ParseNumber(fields[1], 65535, port))
        {
            return std::nullopt;
        }
        return static_cast<uint16_t>(port);
    }

    Fields EncodeShow(bool on)
    {
        return {"SHOW", on ? "1" : "0"};
    }

    std::optional<bool> ParseShow(const Fields& fields)
    {
        if (fields.size() != 2 || fields[0] != "SHOW" || (fields[1] != "0" && fields[1] != "1"))
        {
            return std::nullopt;
        }
        return fields[1] == "1";
    }

    Fields EncodePrismModel(const std::string& key)
    {
        if (key.empty())
        {
            return {"PRISMMODEL"};
        }
        return {"PRISMMODEL", key};
    }

    std::optional<std::string> ParsePrismModel(const Fields& fields)
    {
        if (fields.empty() || fields[0] != "PRISMMODEL")
        {
            return std::nullopt;
        }
        if (fields.size() == 1 || fields[1].empty())
        {
            return std::string{};
        }
        if (!ValidMeshKey(fields[1]))
        {
            return std::nullopt;
        }
        return fields[1];
    }

    bool ValidMeshKey(std::string_view key)
    {
        constexpr size_t Sha256HexChars = 64;
        return key.size() == Sha256HexChars && std::all_of(key.begin(), key.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    Fields EncodePortNames(const std::vector<PeerPortName>& names)
    {
        const size_t count = std::min(names.size(), MaxPeerPorts);
        Fields fields{PortNamesVerb, std::to_string(count)};
        for (size_t i = 0; i < count; ++i)
        {
            fields.push_back(std::to_string(names[i].port));
            fields.push_back(PortNameText(names[i].service));
            fields.push_back(PortNameText(names[i].process));
        }
        return fields;
    }

    std::optional<std::vector<PeerPortName>> ParsePortNames(const Fields& fields)
    {
        unsigned long count = 0;
        if (fields.size() < 2 || fields[0] != PortNamesVerb || !ParseNumber(fields[1], MaxPeerPorts, count) ||
            fields.size() != 2 + PortNameFields * count)
        {
            return std::nullopt;
        }
        std::vector<PeerPortName> names;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t at = 2 + PortNameFields * i;
            unsigned long port = 0;
            if (!ParseNumber(fields[at], 65535, port) || port == 0)
            {
                return std::nullopt;
            }
            names.push_back({static_cast<uint16_t>(port), PortNameText(fields[at + 1]), PortNameText(fields[at + 2])});
        }
        std::sort(names.begin(), names.end(), [](const PeerPortName& a, const PeerPortName& b) { return a.port < b.port; });
        return names;
    }

    std::string EncodeBeacon(const Beacon& beacon)
    {
        std::string flags;
        flags += beacon.query ? QueryFlag : '-';
        flags += beacon.goodbye ? GoodbyeFlag : '-';
        flags += beacon.asleep ? AsleepFlag : '-';
        return Join({std::string(BeaconMagic) + std::to_string(ProtocolVersion), beacon.fingerprint, std::to_string(beacon.port), flags,
            SanitizeText(beacon.name, MaxPeerNameBytes)});
    }

    std::optional<Beacon> ParseBeacon(std::string_view data)
    {
        if (data.size() > MaxBeaconBytes)
        {
            return std::nullopt;
        }
        const Fields fields = ParseFields(data);
        if (fields.size() != 5 || fields[0] != std::string(BeaconMagic) + std::to_string(ProtocolVersion) || !ValidFingerprint(fields[1]) ||
            fields[3].size() != 3)
        {
            return std::nullopt;
        }
        char* end = nullptr;
        const long port = std::strtol(fields[2].c_str(), &end, PortBase);
        if (end == fields[2].c_str() || *end != '\0' || port <= 0 || port > 65535)
        {
            return std::nullopt;
        }
        Beacon beacon;
        beacon.fingerprint = fields[1];
        beacon.port = static_cast<uint16_t>(port);
        beacon.query = fields[3][0] == QueryFlag;
        beacon.goodbye = fields[3][1] == GoodbyeFlag;
        beacon.asleep = fields[3][2] == AsleepFlag;
        beacon.name = SanitizeText(fields[4], MaxPeerNameBytes);
        return beacon;
    }

    std::string EncodeFrame(const Fields& fields)
    {
        const std::string payload = Join(fields);
        std::string out(HeaderBytes, '\0');
        for (size_t i = 0; i < HeaderBytes; ++i)
        {
            out[i] = static_cast<char>((payload.size() >> (ByteBits * (HeaderBytes - 1 - i))) & 0xff);
        }
        return out + payload;
    }

    std::optional<size_t> FrameLength(const unsigned char header[4])
    {
        size_t length = 0;
        for (size_t i = 0; i < HeaderBytes; ++i)
        {
            length = (length << ByteBits) | header[i];
        }
        if (length > MaxFrameBytes)
        {
            return std::nullopt;
        }
        return length;
    }

    Fields ParseFields(std::string_view payload)
    {
        Fields fields;
        size_t start = 0;
        while (true)
        {
            const size_t newline = payload.find('\n', start);
            if (newline == std::string_view::npos)
            {
                fields.emplace_back(payload.substr(start));
                break;
            }
            fields.emplace_back(payload.substr(start, newline - start));
            start = newline + 1;
        }
        return fields;
    }
}
