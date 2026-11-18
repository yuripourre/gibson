#include "Untrusted.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(FromAnotherComputer, AWindowsReceivedPathIsForeign)
    {
        EXPECT_TRUE(FromAnotherComputer("C:\\Users\\me\\Public\\Received\\studio\\notes.txt"));
        EXPECT_FALSE(FromAnotherComputer("C:\\Users\\me\\Public\\notes.txt"));
    }
}
