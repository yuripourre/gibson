#include "ExePath.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ExecutablePath, IsNotEmpty)
    {
        EXPECT_FALSE(ExecutablePath().empty());
    }
}
