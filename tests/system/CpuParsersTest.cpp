#include "CpuParsers.h"

#include "ProcFixtures.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using namespace ProcFixtures;

    TEST(ParseCpuStat, CountsIdleAndIowaitAsNotBusy)
    {
        const auto rows = ParseCpuStat(Stat);
        ASSERT_EQ(rows.size(), 3u);
        // total 1000, idle 800 + iowait 50
        EXPECT_EQ(rows[0], (std::pair<uint64_t, uint64_t>{150, 1000}));
        EXPECT_EQ(rows[1], (std::pair<uint64_t, uint64_t>{80, 500}));
    }
}
