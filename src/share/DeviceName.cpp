#include "DeviceName.h"

#include "Names.h"
#include "Text.h"

#include <glib.h>

#ifdef __APPLE__
#include <SystemConfiguration/SystemConfiguration.h>
#endif

namespace Gibson
{
    namespace
    {
        constexpr const char* MachineInfo = "/etc/machine-info";
        constexpr const char* PrettyKey = "PRETTY_HOSTNAME=";
        constexpr size_t MinQuotedLength = 2;

        std::string PrettyFromGroupedFile()
        {
            if (g_autoptr(GKeyFile) info = g_key_file_new(); g_key_file_load_from_file(info, MachineInfo, G_KEY_FILE_NONE, nullptr))
            {
                if (g_autofree char* value = g_key_file_get_string(info, G_KEY_FILE_DESKTOP_GROUP, "PRETTY_HOSTNAME", nullptr))
                {
                    return value;
                }
            }
            return {};
        }

        // machine-info has no group header, so GKeyFile cannot read it: scan lines.
        std::string PrettyFromLines()
        {
            std::string pretty;
            g_autofree char* data = nullptr;
            if (!g_file_get_contents(MachineInfo, &data, nullptr, nullptr))
            {
                return pretty;
            }
            const std::string key = PrettyKey;
            for (const std::string& line : Lines(data))
            {
                if (line.rfind(key, 0) != 0)
                {
                    continue;
                }
                pretty = line.substr(key.size());
                if (pretty.size() >= MinQuotedLength && (pretty.front() == '"' || pretty.front() == '\'') && pretty.back() == pretty.front())
                {
                    pretty = pretty.substr(1, pretty.size() - MinQuotedLength);
                }
            }
            return pretty;
        }

#ifdef __APPLE__
        // The Computer Name of System Settings, General, About ("Ana's MacBook Air").
        std::string PrettyFromComputerName()
        {
            CFStringRef name = SCDynamicStoreCopyComputerName(nullptr, nullptr);
            if (name == nullptr)
            {
                return {};
            }
            char buffer[256] = {};
            const bool ok = CFStringGetCString(name, buffer, sizeof(buffer), kCFStringEncodingUTF8);
            CFRelease(name);
            return ok ? std::string(buffer) : std::string();
        }
#endif
    }

    std::string DeviceName()
    {
#ifdef __APPLE__
        if (const std::string computer = PrettyFromComputerName(); !computer.empty())
        {
            return SanitizeText(computer, MaxPeerNameBytes);
        }
#endif
        std::string pretty = PrettyFromGroupedFile();
        if (pretty.empty())
        {
            pretty = PrettyFromLines();
        }
        if (!pretty.empty())
        {
            return SanitizeText(pretty, MaxPeerNameBytes);
        }
        // Just the name: the host name is often the same on every computer ("fedora") and says nothing.
        // Two computers that end up with one name are told apart by the table (PeerTable::Views).
        const std::string user = g_get_real_name();
        if (!user.empty() && user != "Unknown")
        {
            return SanitizeText(user, MaxPeerNameBytes);
        }
        return SanitizeText(g_get_host_name(), MaxPeerNameBytes);
    }

    std::string WithoutHost(const std::string& name)
    {
        const size_t on = name.rfind(" on ");
        if (on == std::string::npos || on == 0)
        {
            return name;
        }
        const std::string host = name.substr(on + 4);
        return host.empty() || host.find(' ') != std::string::npos ? name : name.substr(0, on);
    }
}
