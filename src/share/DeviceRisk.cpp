#include "DeviceRisk.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace Gibson
{
    namespace
    {
        struct PortInfo
        {
            const char* service;
            // Never wanted on anything but a computer or a router set up for it.
            bool alwaysRed;
            const char* why;
        };

        const std::map<uint16_t, PortInfo>& Ports()
        {
            static const std::map<uint16_t, PortInfo> ports{
                {21, {"FTP", false, "file transfer, often with no or default passwords"}},
                {22, {"SSH", false, "a remote shell"}},
                {23, {"Telnet", true, "a remote shell with no encryption: what botnets such as Mirai log in through"}},
                {25, {"SMTP", false, "a mail server"}},
                {53, {"DNS", false, "a name server"}},
                {80, {"HTTP", false, "a web page or API"}},
                {111, {"RPC", false, "Unix remote procedure calls"}},
                {139, {"NetBIOS", false, "Windows file sharing (old)"}},
                {443, {"HTTPS", false, "a web page or API"}},
                {445, {"SMB", false, "Windows file sharing"}},
                {515, {"LPD", false, "printing"}},
                {554, {"RTSP", false, "a video stream (cameras)"}},
                {631, {"IPP", false, "printing"}},
                {1080, {"SOCKS proxy", true, "relays other people's traffic: malware sells such proxies"}},
                {1883, {"MQTT", false, "a device message broker, often with no password"}},
                {1900, {"UPnP", false, "device discovery"}},
                {2323, {"Telnet (alternate)", true, "the port Mirai-like botnets open a shell on"}},
                {2375, {"Docker API", false, "the Docker engine's control port; a plain GET of /version shows when it asks for no login"}},
                {3128, {"HTTP proxy", true, "relays other people's traffic"}},
                {3389, {"RDP", false, "Windows remote desktop"}},
                {4444, {"Backdoor (Metasploit)", true, "the default port of a well-known remote-control tool"}},
                {5000, {"UPnP / web", false, "a device's web or UPnP service"}},
                {5037, {"ADB server", true, "Android debugging"}},
                {5353, {"mDNS", false, "name announcements"}},
                {5555, {"ADB (Android debugging)", true,
                           "gives full control of an Android device to anyone on the network: the usual way Android TVs and boxes are taken over (ADB.Miner and others)"}},
                {5900, {"VNC", false, "remote desktop"}},
                {6379, {"Redis", false, "a database, often with no password"}},
                {6466, {"Android TV remote", false, "the Google TV remote app"}},
                {6467, {"Android TV remote", false, "the Google TV remote app"}},
                {6667, {"IRC", true, "chat, and the classic way botnets take orders"}},
                {7000, {"AirPlay", false, "screen and audio casting"}},
                {8008, {"Google Cast", false, "casting"}},
                {8009, {"Google Cast", false, "casting"}},
                {8080, {"HTTP (alternate)", false, "a web page or API"}},
                {8443, {"Google Cast / HTTPS", false, "casting, or a web page"}},
                {8888, {"HTTP proxy", true, "relays other people's traffic"}},
                {9000, {"Web / control", false, "a device's control service"}},
                {9080, {"Web / control", false, "a device's control service"}},
                {9100, {"Raw printing", false, "printing"}},
                {9200, {"Elasticsearch", false, "a search database; a plain GET of / shows when it asks for no login"}},
                {10001, {"Google setup", false, "a Google device's setup service"}},
                {11211, {"Memcached", false, "a cache with no authentication"}},
                {27017, {"MongoDB", false, "a database, often with no password"}},
                {31337, {"Backdoor", true, "a port old backdoors listen on"}},
                {50001, {"Sony control", false, "Sony TV control"}},
                {52323, {"Sony DLNA", false, "Sony media sharing"}},
                {62078, {"iPhone sync", false, "an Apple device's sync service"}},
            };
            return ports;
        }

        std::string Lower(std::string text)
        {
            for (char& c : text)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return text;
        }

        bool Has(const std::string& text, std::initializer_list<const char*> words)
        {
            return std::any_of(words.begin(), words.end(), [&](const char* word) { return text.find(word) != std::string::npos; });
        }

        // What a device of this kind is expected to have open.
        bool Expected(DeviceKind kind, uint16_t port)
        {
            switch (kind)
            {
            case DeviceKind::Speaker:
                // Google's cast devices (Nest, Chromecast) also keep 9000 open.
                return port == 8008 || port == 8009 || port == 8443 || port == 9000 || port == 10001 || port == 80 || port == 443 || port == 5353;
            case DeviceKind::Tv:
                return port == 8008 || port == 8009 || port == 8443 || port == 10001 || port == 80 || port == 443 || port == 6466 || port == 6467 ||
                       port == 7000 || port == 9000 || port == 9080 || port == 50001 || port == 52323 || port == 1900 || port == 5000;
            case DeviceKind::Router:
                return port == 53 || port == 80 || port == 443 || port == 8080 || port == 8443 || port == 1900 || port == 5000 || port == 22 ||
                       port == 139 || port == 445;
            case DeviceKind::Printer:
                return port == 80 || port == 443 || port == 515 || port == 631 || port == 9100 || port == 8080;
            case DeviceKind::Phone:
                return port == 62078 || port == 7000;
            case DeviceKind::Computer:
                return port == 22 || port == 80 || port == 443 || port == 139 || port == 445 || port == 631 || port == 3389 || port == 5900 ||
                       port == 8080 || port == 111 || port == 5000 || port == 7000;
            case DeviceKind::Unknown:
                return false;
            }
            return false;
        }

        // Ports that are a red flag on this kind though fine on a computer.
        bool RedOn(DeviceKind kind, uint16_t port)
        {
            const bool appliance = kind == DeviceKind::Tv || kind == DeviceKind::Speaker || kind == DeviceKind::Phone;
            return appliance && (port == 22 || port == 21 || port == 3389 || port == 5900);
        }
    }

    DeviceKind KindOfDevice(const NetworkDevice& device)
    {
        if (device.router)
        {
            return DeviceKind::Router;
        }
        const std::string name = Lower(device.name);
        const std::string vendor = Lower(device.vendor);
        if (Has(name, {"nest", "chromecast", "google-home", "googlehome", "speaker", "sonos", "echo"}))
        {
            return DeviceKind::Speaker;
        }
        if (Has(name, {"tv", "bravia", "roku", "firetv", "shield"}) || Has(vendor, {"sony", "roku", "tcl", "hisense", "vizio", "lg electronics"}))
        {
            return DeviceKind::Tv;
        }
        if (Has(name, {"printer", "epson", "brother", "canon", "laserjet", "officejet"}) || Has(vendor, {"seiko epson", "brother", "canon"}))
        {
            return DeviceKind::Printer;
        }
        // "android-d3ad431725891600" is the name an Android phone gives itself by default.
        const bool androidDefault = name.size() == 24 && name.starts_with("android-") &&
                                    std::all_of(name.begin() + 8, name.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
        if (Has(name, {"pixel", "iphone", "ipad", "galaxy", "phone"}) || androidDefault)
        {
            return DeviceKind::Phone;
        }
        if (Has(vendor, {"google"}))
        {
            return DeviceKind::Speaker;
        }
        // An Android device that is no phone by name: a TV or a box, which is where ADB is dangerous.
        if (Has(name, {"android"}))
        {
            return DeviceKind::Tv;
        }
        if (Has(name, {"fedora", "ubuntu", "debian", "desktop", "laptop", "macbook", "imac", "pc"}) ||
            Has(vendor, {"fujitsu", "dell", "lenovo", "hewlett", "intel", "micro-star", "asrock", "gigabyte", "apple"}))
        {
            return DeviceKind::Computer;
        }
        return DeviceKind::Unknown;
    }

    std::string DeviceKindName(DeviceKind kind)
    {
        switch (kind)
        {
        case DeviceKind::Speaker:
            return "a smart speaker or cast device";
        case DeviceKind::Tv:
            return "a TV or media box";
        case DeviceKind::Router:
            return "the router";
        case DeviceKind::Phone:
            return "a phone or tablet";
        case DeviceKind::Computer:
            return "a computer";
        case DeviceKind::Printer:
            return "a printer";
        case DeviceKind::Unknown:
            return "a device of unknown kind";
        }
        return {};
    }

    const std::vector<uint16_t>& CheckedPorts()
    {
        static const std::vector<uint16_t> ports = [] {
            std::vector<uint16_t> out;
            for (const auto& [port, info] : Ports())
            {
                (void)info;
                // 53 and 5353 are mostly UDP; a TCP try says little.
                if (port != 5353)
                {
                    out.push_back(port);
                }
            }
            return out;
        }();
        return ports;
    }

    DeviceAssessment AssessPorts(DeviceKind kind, const std::vector<uint16_t>& open)
    {
        return AssessDevice(kind, open, {});
    }

    DeviceAssessment AssessDevice(DeviceKind kind, const std::vector<uint16_t>& open, const std::vector<Exposure>& exposures)
    {
        DeviceAssessment assessment;
        assessment.kind = kind;
        std::vector<std::string> red;
        // What the probes actually confirmed open is a red flag of its own: not
        // "this port could be bad", but "this door is open".
        std::vector<uint16_t> exposed;
        for (const Exposure& exposure : exposures)
        {
            assessment.findings.push_back({exposure.port, PortVerdict::RedFlag, exposure.detail, {}});
            red.push_back(exposure.detail);
            exposed.push_back(exposure.port);
        }
        for (const uint16_t port : open)
        {
            // A port an exposure already covers is that one door: not listed twice.
            if (std::find(exposed.begin(), exposed.end(), port) != exposed.end())
            {
                continue;
            }
            const auto info = Ports().find(port);
            PortFinding finding;
            finding.port = port;
            finding.service = info != Ports().end() ? info->second.service : "port " + std::to_string(port);
            finding.why = info != Ports().end() ? info->second.why : std::string();
            const bool alwaysRed = info != Ports().end() && info->second.alwaysRed;
            if (alwaysRed || RedOn(kind, port))
            {
                finding.verdict = PortVerdict::RedFlag;
                red.push_back(finding.service + " (" + std::to_string(port) + ")");
            }
            else
            {
                finding.verdict = Expected(kind, port) ? PortVerdict::Expected : PortVerdict::WorthALook;
            }
            assessment.findings.push_back(std::move(finding));
        }
        // Red flags first, then what is worth a look, then what is expected.
        std::stable_sort(assessment.findings.begin(), assessment.findings.end(),
            [](const PortFinding& a, const PortFinding& b) { return static_cast<int>(a.verdict) > static_cast<int>(b.verdict); });
        assessment.red = !red.empty();
        if (assessment.red)
        {
            std::string list;
            for (const std::string& item : red)
            {
                list += (list.empty() ? "" : ", ") + item;
            }
            assessment.warning = "Open: " + list;
        }
        return assessment;
    }

    std::string DeviceReport(const NetworkDevice& device, const DeviceAssessment& assessment)
    {
        std::string report = device.address + (device.mac.empty() ? "" : " · " + device.mac) + "\nLooks like " + DeviceKindName(assessment.kind) +
                             (device.vendor.empty() ? "" : " (" + device.vendor + ")") + ".\n";
        if (!device.model.empty())
        {
            report += "Model: " + device.model + "\n";
        }
        if (!device.software.empty())
        {
            report += "Software: " + device.software + "\n";
        }
        report += "\n";
        const size_t tried = CheckedPorts().size();
        if (assessment.findings.empty())
        {
            report += "None of the " + std::to_string(tried) + " ports tried is open.\n";
        }
        bool advice = false;
        for (const PortFinding& finding : assessment.findings)
        {
            const char* mark = finding.verdict == PortVerdict::RedFlag ? "RED FLAG" : finding.verdict == PortVerdict::WorthALook ? "Worth a look" : "Expected";
            report += std::string(mark) + ": " + finding.service + ", port " + std::to_string(finding.port) + (finding.why.empty() ? "" : ": " + finding.why) + "\n";
            advice = advice || finding.verdict == PortVerdict::RedFlag;
        }
        if (advice)
        {
            report += "\nWhat to do: update its software; turn off developer options and network debugging (ADB) if it has them; "
                      "if you did not turn on what is flagged, reset it to factory settings and change your Wi-Fi password.\n";
        }
        else if (!assessment.findings.empty())
        {
            report += "\nNothing known to be dangerous is open.\n";
        }
        report += "\nThis tried " + std::to_string(tried) +
                  " TCP ports from this computer. It cannot see what the device says to the internet, nor whether its "
                  "software is up to date, so no red flag does not mean it is clean. Your router's list of clients and its "
                  "traffic page can show more.";
        return report;
    }
}
