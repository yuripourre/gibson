#include "Wire.h"

#include "Names.h"
#include "VideoParsers.h"

#include <glib.h>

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
        constexpr size_t ShortFingerprintChars = 4;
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

    std::string PairingCode(const std::string& a, const std::string& b)
    {
        const std::string& low = a < b ? a : b;
        const std::string& high = a < b ? b : a;
        const std::string digest = Sha256Hex(low + high);
        // Eight hex digits is plenty for a number below a million.
        const unsigned long value = std::stoul(digest.substr(0, 8), nullptr, 16);
        char text[16];
        std::snprintf(text, sizeof(text), "%0*lu", PairingDigits, value % PairingModulus);
        return text;
    }

    namespace
    {
        constexpr int MaxCores = 4096;
        constexpr int MaxPercent = 100;
        constexpr double MaxBytes = 1e18;
        constexpr size_t StatsHeaderFields = 5;
        constexpr size_t DiskFields = 3;
        constexpr size_t MaxDiskName = 48;
        constexpr const char* OllamaTrailer = "OLLAMA";
        constexpr int OllamaAbsent = 0;
        constexpr int OllamaInstalled = 1;
        constexpr int OllamaRunning = 2;

        int OllamaFlag(const PeerStats& stats)
        {
            if (stats.ollamaRunning)
            {
                return OllamaRunning;
            }
            return stats.ollamaInstalled ? OllamaInstalled : OllamaAbsent;
        }

        void ApplyOllamaFlag(PeerStats& stats, int flag)
        {
            stats.ollamaKnown = true;
            stats.ollamaRunning = flag == OllamaRunning;
            stats.ollamaInstalled = flag >= OllamaInstalled;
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
        if (stats.vramTotal > 0)
        {
            fields.push_back(SanitizeText(VramStatsDiskName(stats.vramName), MaxDiskName));
            fields.push_back(Count(stats.vramUsed));
            fields.push_back(Count(stats.vramTotal));
        }
        if (stats.ollamaKnown)
        {
            fields.push_back(OllamaTrailer);
            fields.push_back(std::to_string(OllamaFlag(stats)));
        }
        return fields;
    }

    std::optional<PeerStats> ParseStats(const Fields& fields)
    {
        Fields body = fields;
        int ollamaFlag = -1;
        if (body.size() >= StatsHeaderFields + 2 && body[body.size() - 2] == OllamaTrailer)
        {
            char* end = nullptr;
            const long flag = std::strtol(body.back().c_str(), &end, 10);
            if (end != body.back().c_str() && *end == '\0' && flag >= OllamaAbsent && flag <= OllamaRunning)
            {
                ollamaFlag = static_cast<int>(flag);
            }
            body.pop_back();
            body.pop_back();
        }
        if (body.size() < StatsHeaderFields || body[0] != "STATS" || (body.size() - StatsHeaderFields) % DiskFields != 0)
        {
            return std::nullopt;
        }
        PeerStats stats;
        stats.cpuPercent = std::clamp(static_cast<int>(ClampedBytes(body[1])), 0, MaxPercent);
        stats.cores = std::clamp(static_cast<int>(ClampedBytes(body[2])), 0, MaxCores);
        stats.memTotal = ClampedBytes(body[4]);
        stats.memUsed = std::min(ClampedBytes(body[3]), stats.memTotal);
        for (size_t i = StatsHeaderFields; i + DiskFields <= body.size() && stats.disks.size() < MaxPeerDisks; i += DiskFields)
        {
            const std::string name = SanitizeText(body[i], MaxDiskName);
            const double total = ClampedBytes(body[i + 2]);
            const double used = std::min(ClampedBytes(body[i + 1]), total);
            if (IsVramStatsDiskName(name))
            {
                stats.vramTotal = total;
                stats.vramUsed = used;
                stats.vramName = VramModelFromStatsDiskName(name);
                continue;
            }
            stats.disks.push_back({name, used, total});
        }
        if (ollamaFlag >= 0)
        {
            ApplyOllamaFlag(stats, ollamaFlag);
        }
        stats.known = true;
        return stats;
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
