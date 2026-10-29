#include "Shape.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(Shape, TracksTheTopAndTheFirstPartsFootprint)
    {
        Shape shape;
        EXPECT_TRUE(shape.Add({1.5f, 0.3f, 0}));
        EXPECT_TRUE(shape.Add({0.5f, 1.0f, 0.3f}));
        EXPECT_EQ(shape.partCount, 2);
        EXPECT_FLOAT_EQ(shape.top, 1.3f);
        EXPECT_FLOAT_EQ(shape.footprint, 1.5f);
    }

    TEST(Shape, HoldsAtMostFiveParts)
    {
        Shape shape;
        for (int i = 0; i < Shape::MaxParts; ++i)
        {
            EXPECT_TRUE(shape.Add({1, 0.1f, static_cast<float>(i)}));
        }
        EXPECT_FALSE(shape.Add({1, 0.1f, 9}));
        EXPECT_EQ(shape.partCount, Shape::MaxParts);
        EXPECT_FLOAT_EQ(shape.top, 4.1f);
    }
}
