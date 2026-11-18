#include "Generation.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(GenSupervisorArgv, NamesTheSupervisor)
    {
        const std::vector<std::string> args = GenSupervisorArgv(30, "/bin/sh", "echo hi");
#ifndef _WIN32
        EXPECT_EQ(args.front(), "/bin/sh");
        EXPECT_EQ(args[1], "-c");
#else
        EXPECT_NE(std::find(args.begin(), args.end(), "supervise"), args.end());
        EXPECT_NE(args.front().find("gibson-gen"), std::string::npos);
#endif
        EXPECT_NE(std::find(args.begin(), args.end(), "30"), args.end());
    }
}
