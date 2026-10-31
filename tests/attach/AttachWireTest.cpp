#include "AttachWire.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(AttachWire, AFrameComesBackWhole)
    {
        AttachDecoder decoder;
        const std::string bytes = EncodeAttachFrame(AttachOutput, std::string("a\nb\0c", 5));
        decoder.Feed(bytes.data(), bytes.size());
        AttachFrame frame;
        ASSERT_TRUE(decoder.Next(frame));
        EXPECT_EQ(frame.type, AttachOutput);
        EXPECT_EQ(frame.payload, std::string("a\nb\0c", 5));
        EXPECT_FALSE(decoder.Next(frame));
    }

    TEST(AttachWire, FramesArriveInPiecesAndTogether)
    {
        AttachDecoder decoder;
        const std::string both = EncodeAttachFrame(AttachInput, "ls\r") + EncodeAttachFrame(AttachInput, "x");
        AttachFrame frame;
        for (size_t i = 0; i + 1 < both.size(); ++i)
        {
            decoder.Feed(&both[i], 1);
        }
        ASSERT_TRUE(decoder.Next(frame));
        EXPECT_EQ(frame.payload, "ls\r");
        EXPECT_FALSE(decoder.Next(frame));
        decoder.Feed(&both.back(), 1);
        ASSERT_TRUE(decoder.Next(frame));
        EXPECT_EQ(frame.payload, "x");
    }

    TEST(AttachWire, AnEmptyPayloadIsAFrame)
    {
        AttachDecoder decoder;
        const std::string bytes = EncodeAttachFrame(AttachOutput, "");
        decoder.Feed(bytes.data(), bytes.size());
        AttachFrame frame;
        ASSERT_TRUE(decoder.Next(frame));
        EXPECT_TRUE(frame.payload.empty());
    }

    TEST(AttachWire, ATooBigFrameBreaksTheStream)
    {
        AttachDecoder decoder;
        const std::string header = std::string(1, AttachOutput) + std::string("\xff\xff\xff\xff", 4);
        decoder.Feed(header.data(), header.size());
        AttachFrame frame;
        EXPECT_FALSE(decoder.Next(frame));
        EXPECT_TRUE(decoder.Broken());
    }

    TEST(AttachWire, SizeAndExitCodesRoundTrip)
    {
        const auto size = ParseSizePayload(SizePayload(213, 57));
        ASSERT_TRUE(size);
        EXPECT_EQ(size->cols, 213);
        EXPECT_EQ(size->rows, 57);
        EXPECT_FALSE(ParseSizePayload("abc"));
        EXPECT_EQ(ParseExitPayload(ExitPayload(0)), 0);
        EXPECT_EQ(ParseExitPayload(ExitPayload(130)), 130);
        EXPECT_EQ(ParseExitPayload(ExitPayload(-1)), -1);
        EXPECT_FALSE(ParseExitPayload("ab"));
    }
}
