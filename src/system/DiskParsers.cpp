#include "DiskParsers.h"

#include "Text.h"

#include <glib.h>

#include <set>

namespace Gibson
{
    std::vector<MountLine> ParseMounts(std::string_view text)
    {
        static const std::set<std::string> real = {"ext4", "ext3", "ext2", "btrfs", "xfs", "vfat", "exfat", "ntfs3", "ntfs", "f2fs", "zfs", "bcachefs"};
        std::vector<MountLine> mounts;
        for (const std::string& line : Lines(text))
        {
            const auto words = Words(line);
            if (words.size() < 3 || !real.count(words[2]))
            {
                continue;
            }
            g_autofree char* path = g_strcompress(words[1].c_str());
            mounts.push_back({words[0], path});
        }
        return mounts;
    }

    std::map<std::string, uint64_t> ParseDiskstats(std::string_view text)
    {
        std::map<std::string, uint64_t> sectors;
        for (const std::string& line : Lines(text))
        {
            // major minor name reads merged sectors-read ms writes merged sectors-written ...
            const auto words = Words(line);
            if (words.size() >= 10)
            {
                sectors[words[2]] = ToNumber(words[5]) + ToNumber(words[9]);
            }
        }
        return sectors;
    }
}
