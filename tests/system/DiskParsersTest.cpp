#include "DiskParsers.h"

#include "ProcFixtures.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using namespace ProcFixtures;

    TEST(ParseMounts, KeepsRealDisksAndUnescapesPaths)
    {
        const auto mounts = ParseMounts(Mounts);
        ASSERT_EQ(mounts.size(), 3u);
        EXPECT_EQ(mounts[0].device, "/dev/nvme0n1p8");
        EXPECT_EQ(mounts[1].path, "/home");
        EXPECT_EQ(mounts[2].path, "/media/My Disk");
    }

    TEST(ParseDiskstats, AddsSectorsReadAndWritten)
    {
        const auto sectors = ParseDiskstats(Diskstats);
        EXPECT_EQ(sectors.at("nvme0n1"), 14481779u + 16865050u);
        EXPECT_EQ(sectors.at("nvme0n1p8"), 1200u);
        EXPECT_EQ(sectors.count("loop0"), 0u);
    }
}
