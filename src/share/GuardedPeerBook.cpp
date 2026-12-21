#include "GuardedPeerBook.h"

#include "Names.h"

namespace Gibson
{
    void GuardedPeerBook::Load()
    {
        std::lock_guard lock(m_mutex);
        m_book.Load();
    }

    bool GuardedPeerBook::IsPaired(const std::string& fingerprint) const
    {
        std::lock_guard lock(m_mutex);
        return m_book.IsPaired(fingerprint);
    }

    bool GuardedPeerBook::IsBlocked(const std::string& fingerprint) const
    {
        std::lock_guard lock(m_mutex);
        return m_book.IsBlocked(fingerprint);
    }

    std::vector<KnownPeer> GuardedPeerBook::Paired() const
    {
        std::lock_guard lock(m_mutex);
        return m_book.Paired();
    }

    std::string GuardedPeerBook::NameOf(const std::string& fingerprint) const
    {
        std::lock_guard lock(m_mutex);
        for (const KnownPeer& peer : m_book.Paired())
        {
            if (peer.fingerprint == fingerprint)
            {
                return peer.name;
            }
        }
        return {};
    }

    std::string GuardedPeerBook::UserOf(const std::string& fingerprint) const
    {
        std::lock_guard lock(m_mutex);
        for (const KnownPeer& peer : m_book.Paired())
        {
            if (peer.fingerprint == fingerprint)
            {
                return peer.user;
            }
        }
        return {};
    }

    void GuardedPeerBook::Pair(const std::string& fingerprint, const std::string& name, const std::string& address, double now,
        const std::string& user, uint16_t port)
    {
        std::lock_guard lock(m_mutex);
        m_book.Pair({fingerprint, SanitizeText(name, MaxPeerNameBytes), address, now, ValidSshAccount(user) ? user : std::string(), port});
        m_book.Save();
    }

    void GuardedPeerBook::Forget(const std::string& fingerprint)
    {
        std::lock_guard lock(m_mutex);
        m_book.Forget(fingerprint);
        m_book.Save();
    }

    void GuardedPeerBook::Block(const std::string& fingerprint)
    {
        std::lock_guard lock(m_mutex);
        m_book.Block(fingerprint);
        m_book.Save();
    }

    void GuardedPeerBook::SaveWith(const std::vector<KnownPeer>& known)
    {
        std::lock_guard lock(m_mutex);
        m_book.Update(known);
        m_book.Save();
    }

    bool GuardedPeerBook::SetIslandPlace(const std::string& fingerprint, float x, float z)
    {
        std::lock_guard lock(m_mutex);
        if (!m_book.SetIslandPlace(fingerprint, x, z))
        {
            return false;
        }
        m_book.Save();
        return true;
    }

    bool GuardedPeerBook::SetIslandLocked(const std::string& fingerprint, bool locked)
    {
        std::lock_guard lock(m_mutex);
        if (!m_book.SetIslandLocked(fingerprint, locked))
        {
            return false;
        }
        m_book.Save();
        return true;
    }
}
