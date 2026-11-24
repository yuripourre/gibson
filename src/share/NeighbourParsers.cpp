#include "NeighbourParsers.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <map>

namespace Gibson
{
    namespace
    {
        constexpr uint32_t ArpComplete = 0x2;
        constexpr uint16_t PtrType = 12;
        constexpr uint16_t InClass = 1;
        constexpr uint16_t ClassMask = 0x7fff;
        constexpr size_t DnsHeaderBytes = 12;
        constexpr size_t MaxNameBytes = 255;
        constexpr int MaxPointerHops = 16;

        std::vector<std::string_view> Lines(std::string_view text)
        {
            std::vector<std::string_view> lines;
            size_t start = 0;
            while (start < text.size())
            {
                size_t end = text.find('\n', start);
                if (end == std::string_view::npos)
                {
                    end = text.size();
                }
                lines.push_back(text.substr(start, end - start));
                start = end + 1;
            }
            return lines;
        }

        std::vector<std::string> Words(std::string_view line)
        {
            std::vector<std::string> words;
            size_t i = 0;
            while (i < line.size())
            {
                while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i])))
                {
                    ++i;
                }
                const size_t start = i;
                while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
                {
                    ++i;
                }
                if (i > start)
                {
                    words.emplace_back(line.substr(start, i - start));
                }
            }
            return words;
        }

        std::optional<uint32_t> Hex32(const std::string& text)
        {
            if (text.empty() || text.size() > 10)
            {
                return std::nullopt;
            }
            char* end = nullptr;
            const unsigned long value = std::strtoul(text.c_str(), &end, 16);
            if (end == text.c_str() || *end != '\0')
            {
                return std::nullopt;
            }
            return static_cast<uint32_t>(value);
        }

        bool ValidMac(std::string_view mac)
        {
            if (mac.size() != 17)
            {
                return false;
            }
            for (size_t i = 0; i < mac.size(); ++i)
            {
                if (i % 3 == 2 ? mac[i] != ':' : !std::isxdigit(static_cast<unsigned char>(mac[i])))
                {
                    return false;
                }
            }
            return mac != "00:00:00:00:00:00";
        }

        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (char& c : out)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }

        void PutU16(std::string& out, uint16_t value)
        {
            out.push_back(static_cast<char>(value >> 8));
            out.push_back(static_cast<char>(value & 0xff));
        }

        uint16_t U16(std::string_view packet, size_t at)
        {
            return static_cast<uint16_t>((static_cast<unsigned char>(packet[at]) << 8) | static_cast<unsigned char>(packet[at + 1]));
        }

        // The name at `at` (labels and compression pointers), and where the
        // record goes on after it in `next`; nullopt for a broken one.
        std::optional<std::string> ReadName(std::string_view packet, size_t at, size_t& next)
        {
            std::string name;
            bool jumped = false;
            int hops = 0;
            while (true)
            {
                if (at >= packet.size())
                {
                    return std::nullopt;
                }
                const auto length = static_cast<unsigned char>(packet[at]);
                if (length == 0)
                {
                    if (!jumped)
                    {
                        next = at + 1;
                    }
                    return name;
                }
                if ((length & 0xc0) == 0xc0)
                {
                    if (at + 1 >= packet.size() || ++hops > MaxPointerHops)
                    {
                        return std::nullopt;
                    }
                    if (!jumped)
                    {
                        next = at + 2;
                    }
                    jumped = true;
                    at = static_cast<size_t>(((length & 0x3f) << 8) | static_cast<unsigned char>(packet[at + 1]));
                    continue;
                }
                if ((length & 0xc0) != 0 || at + 1 + length > packet.size() || name.size() + length + 1 > MaxNameBytes)
                {
                    return std::nullopt;
                }
                name.append(packet.substr(at + 1, length));
                name.push_back('.');
                at += 1 + length;
            }
        }

        // A name fit to show: printable ASCII and UTF-8, no control characters.
        bool Printable(std::string_view name)
        {
            return !name.empty() && std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
        }
    }

    std::vector<NeighbourEntry> ParseArpTable(std::string_view text)
    {
        std::vector<NeighbourEntry> entries;
        bool header = true;
        for (const std::string_view line : Lines(text))
        {
            if (header)
            {
                header = false;
                continue;
            }
            const std::vector<std::string> words = Words(line);
            if (words.size() < 6)
            {
                continue;
            }
            const uint32_t address = ParseIpv4(words[0]);
            const std::optional<uint32_t> flags = Hex32(words[2]);
            const std::string mac = Lower(words[3]);
            if (address == 0 || !flags || (*flags & ArpComplete) == 0 || !ValidMac(mac))
            {
                continue;
            }
            entries.push_back({address, mac, words[5]});
        }
        return entries;
    }

    std::vector<uint32_t> ParseDefaultGateways(std::string_view text)
    {
        std::vector<uint32_t> gateways;
        bool header = true;
        for (const std::string_view line : Lines(text))
        {
            if (header)
            {
                header = false;
                continue;
            }
            const std::vector<std::string> words = Words(line);
            if (words.size() < 3)
            {
                continue;
            }
            const std::optional<uint32_t> destination = Hex32(words[1]);
            const std::optional<uint32_t> gateway = Hex32(words[2]);
            if (!destination || !gateway || *destination != 0 || *gateway == 0)
            {
                continue;
            }
            // The kernel prints the address as it lies in memory: network order bytes.
            const uint32_t raw = *gateway;
            const uint32_t swapped = (raw >> 24) | ((raw >> 8) & 0xff00) | ((raw << 8) & 0xff0000) | (raw << 24);
            const uint32_t host = std::endian::native == std::endian::little ? swapped : raw;
            if (std::find(gateways.begin(), gateways.end(), host) == gateways.end())
            {
                gateways.push_back(host);
            }
        }
        return gateways;
    }

    std::string MacPrefix(std::string_view mac)
    {
        const std::string lower = Lower(mac);
        if (lower.size() < 8)
        {
            return {};
        }
        std::string prefix = lower.substr(0, 8);
        std::replace(prefix.begin(), prefix.end(), '-', ':');
        return prefix;
    }

    bool IsLocallyAdministered(std::string_view mac)
    {
        if (mac.size() < 2 || !std::isxdigit(static_cast<unsigned char>(mac[0])) || !std::isxdigit(static_cast<unsigned char>(mac[1])))
        {
            return false;
        }
        const unsigned long first = std::strtoul(std::string(mac.substr(0, 2)).c_str(), nullptr, 16);
        return (first & 0x02) != 0;
    }

    std::vector<std::pair<std::string, std::string>> FindOuiVendors(std::string_view ouiText, const std::vector<std::string>& prefixes)
    {
        std::vector<std::pair<std::string, std::string>> found;
        if (prefixes.empty())
        {
            return found;
        }
        for (const std::string_view line : Lines(ouiText))
        {
            // "28-6F-B9   (hex)\t\tNokia Shanghai Bell Co., Ltd."
            if (line.size() < 18 || line[2] != '-' || line[5] != '-' || line.substr(8, 10).find("(hex)") == std::string_view::npos)
            {
                continue;
            }
            const std::string prefix = MacPrefix(line.substr(0, 8));
            if (std::find(prefixes.begin(), prefixes.end(), prefix) == prefixes.end())
            {
                continue;
            }
            std::string_view vendor = line.substr(line.find("(hex)") + 5);
            while (!vendor.empty() && std::isspace(static_cast<unsigned char>(vendor.front())))
            {
                vendor.remove_prefix(1);
            }
            while (!vendor.empty() && std::isspace(static_cast<unsigned char>(vendor.back())))
            {
                vendor.remove_suffix(1);
            }
            if (!vendor.empty())
            {
                found.emplace_back(prefix, std::string(vendor));
            }
        }
        return found;
    }

    std::vector<uint32_t> SweepTargets(const Iface& iface)
    {
        std::vector<uint32_t> targets;
        const uint32_t hostBits = ~iface.netmask;
        // A /31 or /32 has no other hosts to look for; a big subnet is not swept.
        if (iface.netmask == 0 || hostBits < 3 || hostBits + 1 > MaxSweepHosts + 2)
        {
            return targets;
        }
        const uint32_t network = iface.address & iface.netmask;
        for (uint32_t host = 1; host < hostBits; ++host)
        {
            const uint32_t address = network | host;
            if (address != iface.address)
            {
                targets.push_back(address);
            }
        }
        return targets;
    }

    std::string MdnsReverseQuery(uint32_t address, uint16_t id)
    {
        std::string packet;
        PutU16(packet, id);
        PutU16(packet, 0);
        PutU16(packet, 1);
        PutU16(packet, 0);
        PutU16(packet, 0);
        PutU16(packet, 0);
        for (int shift = 0; shift < 32; shift += 8)
        {
            const std::string label = std::to_string((address >> shift) & 0xff);
            packet.push_back(static_cast<char>(label.size()));
            packet += label;
        }
        for (const char* label : {"in-addr", "arpa"})
        {
            packet.push_back(static_cast<char>(std::string_view(label).size()));
            packet += label;
        }
        packet.push_back('\0');
        PutU16(packet, PtrType);
        PutU16(packet, InClass);
        return packet;
    }

    std::string ParsePtrAnswer(std::string_view packet, uint16_t id)
    {
        if (packet.size() < DnsHeaderBytes || U16(packet, 0) != id || (U16(packet, 2) & 0x8000) == 0)
        {
            return {};
        }
        const uint16_t questions = U16(packet, 4);
        const uint16_t answers = U16(packet, 6);
        size_t at = DnsHeaderBytes;
        for (uint16_t i = 0; i < questions; ++i)
        {
            size_t next = 0;
            if (!ReadName(packet, at, next) || next + 4 > packet.size())
            {
                return {};
            }
            at = next + 4;
        }
        for (uint16_t i = 0; i < answers; ++i)
        {
            size_t next = 0;
            if (!ReadName(packet, at, next) || next + 10 > packet.size())
            {
                return {};
            }
            const uint16_t type = U16(packet, next);
            const uint16_t klass = U16(packet, next + 2) & ClassMask;
            const uint16_t length = U16(packet, next + 8);
            const size_t data = next + 10;
            if (data + length > packet.size())
            {
                return {};
            }
            if (type == PtrType && klass == InClass)
            {
                size_t after = 0;
                const std::optional<std::string> name = ReadName(packet, data, after);
                if (name && Printable(*name))
                {
                    std::string shown = *name;
                    if (shown.ends_with(".local."))
                    {
                        shown.resize(shown.size() - 7);
                    }
                    while (!shown.empty() && shown.back() == '.')
                    {
                        shown.pop_back();
                    }
                    return shown;
                }
            }
            at = data + length;
        }
        return {};
    }

    std::string ShortHostName(std::string_view name)
    {
        std::string out(name);
        while (!out.empty() && out.back() == '.')
        {
            out.pop_back();
        }
        // systemd-resolved's names for the gateway and the outbound address say nothing about the device.
        if (out == "_gateway" || out == "_outbound")
        {
            return {};
        }
        for (const char* suffix : {".local", ".lan", ".home", ".localdomain", ".home.arpa", ".internal"})
        {
            if (out.size() > std::string_view(suffix).size() && out.ends_with(suffix))
            {
                out.resize(out.size() - std::string_view(suffix).size());
                break;
            }
        }
        return out;
    }

    std::string NmSecurity(uint32_t flags, uint32_t wpaFlags, uint32_t rsnFlags)
    {
        // NM_802_11_AP_SEC_KEY_MGMT_PSK, _802_1X, _SAE, _OWE.
        constexpr uint32_t Psk = 0x100;
        constexpr uint32_t Eap = 0x200;
        constexpr uint32_t Sae = 0x400;
        constexpr uint32_t Owe = 0x800;
        constexpr uint32_t Privacy = 0x1;
        const bool sae = (rsnFlags & Sae) != 0;
        const bool wpa2 = (rsnFlags & (Psk | Eap)) != 0;
        if (sae && wpa2)
        {
            return "WPA2/WPA3";
        }
        if (sae || (rsnFlags & Owe) != 0)
        {
            return "WPA3";
        }
        if (wpa2)
        {
            return "WPA2";
        }
        if (wpaFlags != 0)
        {
            return "WPA";
        }
        return (flags & Privacy) != 0 ? "WEP" : "Open";
    }

    std::vector<WifiNetwork> MergeAccessPoints(const std::vector<AccessPoint>& points, size_t max)
    {
        std::vector<WifiNetwork> networks;
        std::map<std::string, size_t> byName;
        for (const AccessPoint& point : points)
        {
            const bool hidden = point.ssid.empty();
            const std::string name = hidden ? std::string("(hidden)") : point.ssid;
            const auto found = hidden ? byName.end() : byName.find(name);
            if (found == byName.end())
            {
                if (!hidden)
                {
                    byName[name] = networks.size();
                }
                networks.push_back({name, std::clamp(point.strength, 0, 100), point.frequency, point.security, point.active,
                    point.active ? point.iface : std::string(), 1});
                continue;
            }
            WifiNetwork& network = networks[found->second];
            ++network.accessPoints;
            if (point.active && !network.connected)
            {
                network.connected = true;
                network.iface = point.iface;
            }
            if (point.strength > network.strength)
            {
                network.strength = std::clamp(point.strength, 0, 100);
                network.frequency = point.frequency;
                network.security = point.security;
            }
        }
        // The one this computer is on, then the named ones, then the hidden; each by strength.
        std::stable_sort(networks.begin(), networks.end(), [](const WifiNetwork& a, const WifiNetwork& b) {
            if (a.connected != b.connected)
            {
                return a.connected;
            }
            const bool aHidden = a.ssid == "(hidden)";
            const bool bHidden = b.ssid == "(hidden)";
            return aHidden != bHidden ? !aHidden : a.strength > b.strength;
        });
        if (networks.size() > max)
        {
            networks.resize(max);
        }
        return networks;
    }
}
