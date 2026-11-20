#include "Qr.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        // The 7x7 finder pattern whose top left is (x0, y0): a dark ring, a light ring, a dark 3x3.
        bool HasFinder(const QrMatrix& qr, int x0, int y0)
        {
            for (int y = 0; y < 7; ++y)
            {
                for (int x = 0; x < 7; ++x)
                {
                    const bool ring = x == 0 || x == 6 || y == 0 || y == 6;
                    const bool core = x >= 2 && x <= 4 && y >= 2 && y <= 4;
                    if (qr.At(x0 + x, y0 + y) != (ring || core))
                    {
                        return false;
                    }
                }
            }
            return true;
        }
    }

    TEST(MakeQr, DrawsTheThreeFinderPatterns)
    {
        const QrMatrix qr = MakeQr("http://192.168.50.250:47616/#12345678");
        // Version 2 (25 modules) holds 38 characters at this correction level; 3 (29) at most.
        EXPECT_GE(qr.size, 25);
        EXPECT_LE(qr.size, 33);
        EXPECT_EQ((qr.size - 21) % 4, 0);
        EXPECT_TRUE(HasFinder(qr, 0, 0));
        EXPECT_TRUE(HasFinder(qr, qr.size - 7, 0));
        EXPECT_TRUE(HasFinder(qr, 0, qr.size - 7));
    }

    TEST(MakeQr, GivesTheSameCodeForTheSameText)
    {
        EXPECT_EQ(MakeQr("a").dark, MakeQr("a").dark);
        EXPECT_NE(MakeQr("a").dark, MakeQr("b").dark);
    }

    TEST(MakeQr, IsEmptyWhenTheTextIsTooLong)
    {
        EXPECT_EQ(MakeQr(std::string(5000, 'x')).size, 0);
        EXPECT_FALSE(MakeQr(std::string(5000, 'x')).At(0, 0));
    }
}
