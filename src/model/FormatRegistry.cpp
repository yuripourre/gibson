#include "FormatRegistry.h"

namespace Gibson
{
    FormatRegistry::FormatRegistry(FileFormat fallback)
    {
        m_formats.push_back(std::move(fallback));
    }

    FormatId FormatRegistry::Add(FileFormat format)
    {
        if (Has(format.name))
        {
            return 0;
        }
        m_formats.push_back(std::move(format));
        return static_cast<FormatId>(m_formats.size() - 1);
    }

    FormatId FormatRegistry::Match(const FileFacts& file) const
    {
        FormatId best = 0;
        int bestScore = 0;
        for (size_t id = 1; id < m_formats.size(); ++id)
        {
            const FormatMatcher* matcher = m_formats[id].matcher.get();
            const int score = matcher ? matcher->Score(file) : 0;
            if (score > bestScore)
            {
                best = static_cast<FormatId>(id);
                bestScore = score;
            }
        }
        return best;
    }

    const FileFormat& FormatRegistry::Get(FormatId id) const
    {
        return id < m_formats.size() ? m_formats[id] : m_formats.front();
    }

    FormatId FormatRegistry::ByName(std::string_view name) const
    {
        for (size_t id = 0; id < m_formats.size(); ++id)
        {
            if (m_formats[id].name == name)
            {
                return static_cast<FormatId>(id);
            }
        }
        return 0;
    }

    bool FormatRegistry::Has(std::string_view name) const
    {
        for (const FileFormat& format : m_formats)
        {
            if (format.name == name)
            {
                return true;
            }
        }
        return false;
    }
}
