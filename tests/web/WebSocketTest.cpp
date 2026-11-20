#include "WebSocket.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        // A client frame: masked, as browsers send them.
        std::string Masked(WsOpcode opcode, const std::string& payload, bool fin = true)
        {
            const uint8_t mask[4] = {0x37, 0xfa, 0x21, 0x3d};
            std::string out;
            out.push_back(static_cast<char>((fin ? 0x80 : 0) | static_cast<uint8_t>(opcode)));
            if (payload.size() < 126)
            {
                out.push_back(static_cast<char>(0x80 | payload.size()));
            }
            else
            {
                out.push_back(static_cast<char>(0x80 | 126));
                out.push_back(static_cast<char>(payload.size() >> 8));
                out.push_back(static_cast<char>(payload.size() & 0xFF));
            }
            out.append(reinterpret_cast<const char*>(mask), 4);
            for (size_t i = 0; i < payload.size(); ++i)
            {
                out.push_back(static_cast<char>(static_cast<uint8_t>(payload[i]) ^ mask[i % 4]));
            }
            return out;
        }
    }

    TEST(WebSocketAccept, MatchesTheRfcExample)
    {
        EXPECT_EQ(WebSocketAccept("dGhlIHNhbXBsZSBub25jZQ=="), "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    }

    TEST(EncodeWsFrame, UsesTheShortAndLongLengthForms)
    {
        EXPECT_EQ(EncodeWsFrame(WsOpcode::Text, "hi"), std::string("\x81\x02hi", 4));
        const std::string medium(300, 'x');
        const std::string frame = EncodeWsFrame(WsOpcode::Binary, medium);
        EXPECT_EQ(frame.substr(0, 4), std::string("\x82\x7e\x01\x2c", 4));
        EXPECT_EQ(frame.size(), 304u);
        const std::string frame64 = EncodeWsFrame(WsOpcode::Binary, std::string(70000, 'y'));
        EXPECT_EQ(static_cast<uint8_t>(frame64[1]), 127);
        EXPECT_EQ(frame64.size(), 10u + 70000);
    }

    TEST(WsReader, UnmasksAFrameArrivingInPieces)
    {
        WsReader reader;
        const std::string frame = Masked(WsOpcode::Text, "r80,24");
        reader.Feed(frame.substr(0, 3));
        EXPECT_FALSE(reader.Next());
        reader.Feed(frame.substr(3));
        const auto got = reader.Next();
        ASSERT_TRUE(got);
        EXPECT_EQ(got->opcode, WsOpcode::Text);
        EXPECT_EQ(got->payload, "r80,24");
        EXPECT_FALSE(reader.Next());
        EXPECT_FALSE(reader.Failed());
    }

    TEST(WsReader, ReadsTwoFramesAndALongOne)
    {
        WsReader reader;
        const std::string longPayload(500, 'z');
        reader.Feed(Masked(WsOpcode::Binary, "a") + Masked(WsOpcode::Binary, longPayload));
        EXPECT_EQ(reader.Next()->payload, "a");
        EXPECT_EQ(reader.Next()->payload, longPayload);
    }

    TEST(WsReader, JoinsFragmentsAndAnswersPingBetweenThem)
    {
        WsReader reader;
        reader.Feed(Masked(WsOpcode::Binary, "ab", false) + Masked(WsOpcode::Ping, "p") + Masked(WsOpcode::Continuation, "cd"));
        const auto ping = reader.Next();
        ASSERT_TRUE(ping);
        EXPECT_EQ(ping->opcode, WsOpcode::Ping);
        const auto whole = reader.Next();
        ASSERT_TRUE(whole);
        EXPECT_EQ(whole->opcode, WsOpcode::Binary);
        EXPECT_EQ(whole->payload, "abcd");
    }

    TEST(WsReader, RefusesUnmaskedFrames)
    {
        WsReader reader;
        reader.Feed(EncodeWsFrame(WsOpcode::Binary, "x"));
        EXPECT_FALSE(reader.Next());
        EXPECT_TRUE(reader.Failed());
    }

    TEST(WsReader, RefusesAMessageOverTheLimit)
    {
        WsReader reader{10};
        reader.Feed(Masked(WsOpcode::Binary, std::string(11, 'x')));
        EXPECT_FALSE(reader.Next());
        EXPECT_TRUE(reader.Failed());
    }

    TEST(WsReader, RefusesAContinuationWithNothingBefore)
    {
        WsReader reader;
        reader.Feed(Masked(WsOpcode::Continuation, "x"));
        EXPECT_FALSE(reader.Next());
        EXPECT_TRUE(reader.Failed());
    }
}
