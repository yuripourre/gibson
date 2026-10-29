#pragma once

// Ready-made ways to recognize a format.

#include "FileFormat.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Score bands, so the more specific evidence wins: a folder is a folder,
    // an exact mime type beats a file name's extension, which beats a mime
    // prefix (and a longer prefix beats a shorter one).
    namespace MatchScore
    {
        constexpr int Directory = 100;
        constexpr int ExactMime = 60;
        constexpr int Extension = 55;
        constexpr int PrefixMime = 20;
    }

    // Files by mime type ("application/pdf"), mime prefix ("image/") or file
    // name extension ("stl", without the dot, any case). Never folders.
    class MimeMatcher : public FormatMatcher
    {
    public:
        struct Rules
        {
            std::vector<std::string> exact;
            std::vector<std::string> prefixes;
            std::vector<std::string> extensions;
        };
        explicit MimeMatcher(Rules rules);
        int Score(const FileFacts& file) const override;

    private:
        Rules m_rules;
    };

    // Folders.
    class DirectoryMatcher : public FormatMatcher
    {
    public:
        int Score(const FileFacts& file) const override;
    };
}
