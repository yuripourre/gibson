#include "LinkRegistry.h"

namespace Gibson
{
    bool LinkRegistry::Preferred(bool outgoing, const std::string& selfFingerprint, const std::string& fingerprint)
    {
        // The lower fingerprint is the one that should have dialed.
        return outgoing == (selfFingerprint < fingerprint);
    }

    bool LinkRegistry::Install(const std::string& fingerprint, const std::string& selfFingerprint, const std::shared_ptr<ControlLink>& link)
    {
        const bool preferred = Preferred(link->Outgoing(), selfFingerprint, fingerprint);
        std::lock_guard lock(m_mutex);
        const auto existing = m_links.find(fingerprint);
        if (existing != m_links.end())
        {
            const bool existingPreferred = Preferred(existing->second->Outgoing(), selfFingerprint, fingerprint);
            if (existingPreferred && !preferred && !existing->second->Done())
            {
                return false;
            }
            existing->second->Shut();
        }
        m_links[fingerprint] = link;
        return true;
    }

    bool LinkRegistry::Release(const std::string& fingerprint, const std::shared_ptr<ControlLink>& link)
    {
        std::lock_guard lock(m_mutex);
        const auto current = m_links.find(fingerprint);
        if (current == m_links.end() || current->second != link)
        {
            return false;
        }
        m_links.erase(current);
        m_subscribers.erase(fingerprint);
        return true;
    }

    void LinkRegistry::Drop(const std::string& fingerprint)
    {
        std::lock_guard lock(m_mutex);
        const auto link = m_links.find(fingerprint);
        if (link != m_links.end())
        {
            link->second->Shut();
            m_links.erase(link);
        }
        m_subscribers.erase(fingerprint);
    }

    void LinkRegistry::SendAll(const Fields& fields)
    {
        std::lock_guard lock(m_mutex);
        for (const auto& [fingerprint, link] : m_links)
        {
            link->Enqueue(fields);
        }
    }

    void LinkRegistry::SendTo(const std::string& fingerprint, const Fields& fields)
    {
        std::lock_guard lock(m_mutex);
        const auto link = m_links.find(fingerprint);
        if (link != m_links.end())
        {
            link->second->Enqueue(fields);
        }
    }

    void LinkRegistry::SendToSubscribers(const Fields& fields)
    {
        std::lock_guard lock(m_mutex);
        for (const std::string& fingerprint : m_subscribers)
        {
            const auto link = m_links.find(fingerprint);
            if (link != m_links.end())
            {
                link->second->Enqueue(fields);
            }
        }
    }

    std::vector<std::shared_ptr<ControlLink>> LinkRegistry::All() const
    {
        std::lock_guard lock(m_mutex);
        std::vector<std::shared_ptr<ControlLink>> links;
        for (const auto& [fingerprint, link] : m_links)
        {
            links.push_back(link);
        }
        return links;
    }

    void LinkRegistry::Subscribe(const std::string& fingerprint)
    {
        std::lock_guard lock(m_mutex);
        m_subscribers.insert(fingerprint);
    }

    void LinkRegistry::Unsubscribe(const std::string& fingerprint)
    {
        std::lock_guard lock(m_mutex);
        m_subscribers.erase(fingerprint);
    }

    bool LinkRegistry::HasSubscribers() const
    {
        std::lock_guard lock(m_mutex);
        return !m_subscribers.empty();
    }
}
