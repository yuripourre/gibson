#include "PeerBook.h"

#include "PrivateFile.h"

#include "Names.h"
#include "Text.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr const char* PeerGroupPrefix = "peer ";
        constexpr const char* BlockedGroup = "blocked";
        constexpr int FileMode = 0600;
        constexpr int FolderMode = 0700;
    }

    void PeerBook::Parse(const std::string& data)
    {
        m_paired.clear();
        m_blocked.clear();
        g_autoptr(GKeyFile) file = g_key_file_new();
        if (data.empty() || !g_key_file_load_from_data(file, data.c_str(), data.size(), G_KEY_FILE_NONE, nullptr))
        {
            return;
        }
        gsize groups = 0;
        g_auto(GStrv) names = g_key_file_get_groups(file, &groups);
        const std::string prefix = PeerGroupPrefix;
        for (gsize i = 0; i < groups; ++i)
        {
            const std::string group = names[i];
            if (group.rfind(prefix, 0) == 0)
            {
                KnownPeer peer;
                peer.fingerprint = group.substr(prefix.size());
                if (!ValidPeerId(peer.fingerprint))
                {
                    continue;
                }
                if (g_autofree char* name = g_key_file_get_string(file, group.c_str(), "name", nullptr))
                {
                    peer.name = SanitizeText(name, MaxPeerNameBytes);
                }
                if (g_autofree char* address = g_key_file_get_string(file, group.c_str(), "address", nullptr))
                {
                    // What ssh will be handed: a damaged or planted entry cannot smuggle an option in.
                    peer.address = ValidDialAddress(address) ? address : std::string();
                }
                if (g_autofree char* user = g_key_file_get_string(file, group.c_str(), "user", nullptr))
                {
                    peer.user = ValidSshAccount(user) ? user : std::string();
                }
                const gint port = g_key_file_get_integer(file, group.c_str(), "port", nullptr);
                peer.port = port > 0 && port < 65536 ? static_cast<uint16_t>(port) : 0;
                peer.lastSeen = g_key_file_get_double(file, group.c_str(), "last-seen", nullptr);
                if (g_key_file_has_key(file, group.c_str(), "island-x", nullptr) && g_key_file_has_key(file, group.c_str(), "island-z", nullptr))
                {
                    peer.hasIsland = true;
                    peer.islandX = static_cast<float>(g_key_file_get_double(file, group.c_str(), "island-x", nullptr));
                    peer.islandZ = static_cast<float>(g_key_file_get_double(file, group.c_str(), "island-z", nullptr));
                }
                peer.locked = g_key_file_get_boolean(file, group.c_str(), "locked", nullptr) != FALSE;
                m_paired.push_back(std::move(peer));
            }
            else if (group == BlockedGroup)
            {
                gsize count = 0;
                g_auto(GStrv) keys = g_key_file_get_keys(file, BlockedGroup, &count, nullptr);
                for (gsize k = 0; k < count; ++k)
                {
                    if (ValidPeerId(keys[k]))
                    {
                        m_blocked.insert(keys[k]);
                    }
                }
            }
        }
    }

    std::string PeerBook::Serialize() const
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        for (const KnownPeer& peer : m_paired)
        {
            const std::string group = PeerGroupPrefix + peer.fingerprint;
            g_key_file_set_string(file, group.c_str(), "name", peer.name.c_str());
            g_key_file_set_string(file, group.c_str(), "address", peer.address.c_str());
            if (!peer.user.empty())
            {
                g_key_file_set_string(file, group.c_str(), "user", peer.user.c_str());
            }
            if (peer.port != 0)
            {
                g_key_file_set_integer(file, group.c_str(), "port", peer.port);
            }
            g_key_file_set_double(file, group.c_str(), "last-seen", peer.lastSeen);
            if (peer.hasIsland)
            {
                g_key_file_set_double(file, group.c_str(), "island-x", peer.islandX);
                g_key_file_set_double(file, group.c_str(), "island-z", peer.islandZ);
            }
            if (peer.locked)
            {
                g_key_file_set_boolean(file, group.c_str(), "locked", TRUE);
            }
        }
        for (const std::string& fingerprint : m_blocked)
        {
            g_key_file_set_boolean(file, BlockedGroup, fingerprint.c_str(), TRUE);
        }
        gsize length = 0;
        g_autofree char* data = g_key_file_to_data(file, &length, nullptr);
        return data ? std::string(data, length) : std::string{};
    }

    void PeerBook::Load()
    {
        Parse(ReadText(m_path));
    }

    bool PeerBook::Save() const
    {
        g_autofree char* folder = g_path_get_dirname(m_path.c_str());
        g_mkdir_with_parents(folder, FolderMode);
        return WritePrivateFile(m_path, Serialize());
    }

    bool PeerBook::IsPaired(const std::string& fingerprint) const
    {
        return std::any_of(m_paired.begin(), m_paired.end(), [&](const KnownPeer& p) { return p.fingerprint == fingerprint; });
    }

    void PeerBook::Pair(const KnownPeer& peer)
    {
        m_blocked.erase(peer.fingerprint);
        for (KnownPeer& existing : m_paired)
        {
            if (existing.fingerprint == peer.fingerprint)
            {
                // A fresh pair without a place keeps where the island already stood.
                const bool keepIsland = existing.hasIsland && !peer.hasIsland;
                const float islandX = existing.islandX;
                const float islandZ = existing.islandZ;
                const bool locked = existing.locked;
                existing = peer;
                if (keepIsland)
                {
                    existing.hasIsland = true;
                    existing.islandX = islandX;
                    existing.islandZ = islandZ;
                }
                existing.locked = locked;
                return;
            }
        }
        m_paired.push_back(peer);
    }

    void PeerBook::Forget(const std::string& fingerprint)
    {
        std::erase_if(m_paired, [&](const KnownPeer& p) { return p.fingerprint == fingerprint; });
    }

    void PeerBook::Block(const std::string& fingerprint)
    {
        Forget(fingerprint);
        m_blocked.insert(fingerprint);
    }

    void PeerBook::Update(const std::vector<KnownPeer>& known)
    {
        for (KnownPeer& existing : m_paired)
        {
            for (const KnownPeer& fresh : known)
            {
                if (fresh.fingerprint == existing.fingerprint)
                {
                    if (!fresh.address.empty())
                    {
                        existing.address = fresh.address;
                    }
                    if (!fresh.user.empty())
                    {
                        existing.user = fresh.user;
                    }
                    if (fresh.port != 0)
                    {
                        existing.port = fresh.port;
                    }
                    existing.lastSeen = std::max(existing.lastSeen, fresh.lastSeen);
                    if (fresh.hasIsland)
                    {
                        existing.hasIsland = true;
                        existing.islandX = fresh.islandX;
                        existing.islandZ = fresh.islandZ;
                    }
                }
            }
        }
    }

    bool PeerBook::SetIslandPlace(const std::string& fingerprint, float x, float z)
    {
        for (KnownPeer& peer : m_paired)
        {
            if (peer.fingerprint == fingerprint)
            {
                peer.hasIsland = true;
                peer.islandX = x;
                peer.islandZ = z;
                return true;
            }
        }
        return false;
    }

    bool PeerBook::SetIslandLocked(const std::string& fingerprint, bool locked)
    {
        for (KnownPeer& peer : m_paired)
        {
            if (peer.fingerprint == fingerprint)
            {
                peer.locked = locked;
                return true;
            }
        }
        return false;
    }
}
