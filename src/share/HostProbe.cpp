#include "HostProbe.h"

#include "Names.h"
#include "Net.h"
#include "Wire.h"

#include <gio/gio.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <set>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxHostBytes = 253;
        constexpr long MaxPort = 65535;

        bool HostCharacter(char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_';
        }

        uint32_t ResolveIpv4(const std::string& host)
        {
            g_autoptr(GResolver) resolver = g_resolver_get_default();
            g_autolist(GInetAddress) found = g_resolver_lookup_by_name(resolver, host.c_str(), nullptr, nullptr);
            for (GList* item = found; item != nullptr; item = item->next)
            {
                GInetAddress* candidate = G_INET_ADDRESS(item->data);
                if (g_inet_address_get_family(candidate) == G_SOCKET_FAMILY_IPV4)
                {
                    g_autofree char* text = g_inet_address_to_string(candidate);
                    return ParseIpv4(text);
                }
            }
            return 0;
        }

        std::string Trimmed(std::string_view text)
        {
            const size_t start = text.find_first_not_of(" \t");
            if (start == std::string_view::npos)
            {
                return {};
            }
            const size_t end = text.find_last_not_of(" \t");
            return std::string(text.substr(start, end - start + 1));
        }
    }

    std::optional<HostAddress> ParseHostAddress(std::string_view text)
    {
        const std::string entry = Trimmed(text);
        HostAddress address{entry, SshPort, {}};
        std::string rest = entry;
        if (const size_t at = rest.find('@'); at != std::string::npos)
        {
            address.user = rest.substr(0, at);
            rest = rest.substr(at + 1);
            if (!ValidSshAccount(address.user))
            {
                return std::nullopt;
            }
        }
        address.host = rest;
        const size_t colon = rest.rfind(':');
        if (colon != std::string::npos)
        {
            const std::string port = rest.substr(colon + 1);
            if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
            {
                return std::nullopt;
            }
            const long number = std::stol(port);
            if (number < 1 || number > MaxPort)
            {
                return std::nullopt;
            }
            address.host = rest.substr(0, colon);
            address.port = static_cast<uint16_t>(number);
        }
        if (address.host.empty() || address.host.size() > MaxHostBytes || address.host.front() == '-' ||
            !std::all_of(address.host.begin(), address.host.end(), HostCharacter))
        {
            return std::nullopt;
        }
        return address;
    }

    void HostProbe::Start(Hosts hosts, Heard heard)
    {
        Stop();
        // A connect on a worker thread asks for the proxy resolver, which loads
        // GIO modules (dconf's settings, then the VFS): loading those on two threads
        // at once deadlocks in GLib. Load them here, on the main thread, first.
        g_proxy_resolver_get_default();
        g_vfs_get_default();
        m_hosts = std::move(hosts);
        m_heard = std::move(heard);
        m_timer = g_timeout_add_seconds(HostProbeSeconds, [](gpointer data) -> gboolean {
            static_cast<HostProbe*>(data)->Round();
            return G_SOURCE_CONTINUE;
        }, this);
        Round();
    }

    void HostProbe::Stop()
    {
        if (m_timer != 0)
        {
            g_source_remove(m_timer);
            m_timer = 0;
        }
    }

    void HostProbe::ProbeNow()
    {
        if (m_timer != 0)
        {
            Round();
        }
    }

    std::string HostProbe::EntryOf(const std::string& fingerprint) const
    {
        for (const auto& [entry, answered] : m_answered)
        {
            if (answered == fingerprint)
            {
                return entry;
            }
        }
        return {};
    }

    void HostProbe::Round()
    {
        const std::vector<std::string> entries = m_hosts ? m_hosts() : std::vector<std::string>{};
        // Entries no longer listed are no longer added computers.
        const std::set<std::string> listed(entries.begin(), entries.end());
        std::erase_if(m_answered, [&](const auto& item) { return listed.count(item.first) == 0; });
        if (m_busy || entries.empty())
        {
            return;
        }
        std::vector<std::pair<std::string, HostAddress>> targets;
        for (const std::string& entry : entries)
        {
            if (const auto address = ParseHostAddress(entry); address && targets.size() < MaxProbedHosts)
            {
                targets.emplace_back(entry, *address);
            }
        }
        if (targets.empty())
        {
            return;
        }
        m_busy = true;
        m_pool.Spawn([this, targets] {
            auto heard = std::make_shared<std::vector<HostHeard>>();
            for (const auto& [entry, target] : targets)
            {
                if (m_pool.Stopping())
                {
                    break;
                }
                std::string error;
                std::unique_ptr<Channel> raw(Channel::ConnectUnpinned(target.host, target.port, target.user, m_identity, error));
                if (!raw)
                {
                    continue;
                }
                TrackedChannel channel(m_tracker, std::move(raw));
                Fields reply;
                if (!channel->WriteFrame({"HELLO"}) || !channel->ReadFrame(reply) || reply.size() < 2 || reply[0] != "OK")
                {
                    continue;
                }
                // A name is looked up: doors are kept by address.
                uint32_t address = ParseIpv4(channel->PeerAddress());
                if (address == 0)
                {
                    address = ResolveIpv4(target.host);
                }
                if (address == 0 || channel->PeerFingerprint() == m_identity.Fingerprint())
                {
                    continue;
                }
                // Who Gibson runs as there: the account typed, or the one it says.
                const std::string user = !target.user.empty() ? target.user : (reply.size() > 2 && ValidSshAccount(reply[2]) ? reply[2] : std::string());
                heard->push_back({entry, channel->PeerFingerprint(), SanitizeText(reply[1], MaxPeerNameBytes), address, target.port, user});
            }
            m_pool.Post([this, heard] {
                m_busy = false;
                for (const HostHeard& one : *heard)
                {
                    m_answered[one.entry] = one.fingerprint;
                    if (m_heard)
                    {
                        m_heard(one);
                    }
                }
            });
        });
    }
}
