#include "Matchers.h"

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        bool EndsWithExtension(std::string_view name, std::string_view extension)
        {
            if (name.size() <= extension.size() || name[name.size() - extension.size() - 1] != '.')
            {
                return false;
            }
            return std::equal(extension.begin(), extension.end(), name.end() - static_cast<long>(extension.size()),
                [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
        }
    }

    MimeMatcher::MimeMatcher(Rules rules)
        : m_rules{std::move(rules)}
    {
    }

    int MimeMatcher::Score(const FileFacts& file) const
    {
        if (file.directory)
        {
            return 0;
        }
        if (std::find(m_rules.exact.begin(), m_rules.exact.end(), file.mime) != m_rules.exact.end())
        {
            return MatchScore::ExactMime;
        }
        int best = 0;
        for (const std::string& extension : m_rules.extensions)
        {
            if (EndsWithExtension(file.name, extension))
            {
                best = MatchScore::Extension;
            }
        }
        for (const std::string& prefix : m_rules.prefixes)
        {
            if (file.mime.starts_with(prefix))
            {
                best = std::max(best, MatchScore::PrefixMime + std::min(static_cast<int>(prefix.size()), 30));
            }
        }
        return best;
    }

    int DirectoryMatcher::Score(const FileFacts& file) const
    {
        return file.directory ? MatchScore::Directory : 0;
    }
}
