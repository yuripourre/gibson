#include "MemoryParsers.h"

#include "ProcFixtures.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using namespace ProcFixtures;

    TEST(ParseMeminfo, ReadsBytes)
    {
        const MemInfo info = ParseMeminfo(Meminfo);
        EXPECT_DOUBLE_EQ(info.total, 16000000.0 * 1024);
        EXPECT_DOUBLE_EQ(info.available, 6000000.0 * 1024);
        EXPECT_DOUBLE_EQ(info.swapTotal, 8000000.0 * 1024);
        EXPECT_DOUBLE_EQ(info.swapFree, 7000000.0 * 1024);
    }

    TEST(ParsePressure, ReadsSomeAvg10)
    {
        EXPECT_DOUBLE_EQ(ParsePressure("some avg10=1.25 avg60=0.50 avg300=0.00 total=280\nfull avg10=9.00\n"), 1.25);
        EXPECT_DOUBLE_EQ(ParsePressure(""), 0);
    }
}
