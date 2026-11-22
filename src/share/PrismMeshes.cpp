#include "PrismMeshes.h"

namespace Gibson
{
    void PrismMeshes::SetShown(const std::string& key)
    {
        std::lock_guard lock(m_mutex);
        m_shown = key;
    }

    std::string PrismMeshes::Shown() const
    {
        std::lock_guard lock(m_mutex);
        return m_shown;
    }

    void PrismMeshes::SetReader(Reader reader)
    {
        std::lock_guard lock(m_mutex);
        m_reader = std::move(reader);
    }

    void PrismMeshes::SetSetter(Setter setter)
    {
        std::lock_guard lock(m_mutex);
        m_setter = std::move(setter);
    }

    std::vector<uint8_t> PrismMeshes::Read(const std::string& key) const
    {
        Reader reader;
        {
            std::lock_guard lock(m_mutex);
            if (key.empty() || key != m_shown || !m_reader)
            {
                return {};
            }
            reader = m_reader;
        }
        std::vector<uint8_t> bytes = reader(key);
        return bytes.size() <= MaxPrismMeshBytes ? bytes : std::vector<uint8_t>{};
    }

    bool PrismMeshes::Set(const std::string& peer, const std::string& key, std::vector<uint8_t> bytes) const
    {
        Setter setter;
        {
            std::lock_guard lock(m_mutex);
            setter = m_setter;
        }
        if (!setter)
        {
            return false;
        }
        setter(peer, key, std::move(bytes));
        return true;
    }
}
