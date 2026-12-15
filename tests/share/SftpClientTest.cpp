#include "SftpClient.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(SftpPath, NormalizesAbsolutePathsAndRefusesClimbing)
    {
        std::string out;
        std::string error;
        EXPECT_TRUE(NormalizeSftpPath("", out, error));
        EXPECT_EQ(out, "/");
        EXPECT_TRUE(NormalizeSftpPath("/", out, error));
        EXPECT_EQ(out, "/");
        EXPECT_TRUE(NormalizeSftpPath("/home/yuri/docs", out, error));
        EXPECT_EQ(out, "/home/yuri/docs");
        EXPECT_TRUE(NormalizeSftpPath("/home//yuri/./docs/", out, error));
        EXPECT_EQ(out, "/home/yuri/docs");
        EXPECT_FALSE(NormalizeSftpPath("home/yuri", out, error));
        EXPECT_FALSE(NormalizeSftpPath("/home/../etc", out, error));
        EXPECT_FALSE(NormalizeSftpPath(std::string("/a/\0/b", 6), out, error));
    }
}
