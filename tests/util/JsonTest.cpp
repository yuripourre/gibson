#include "Json.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(Json, ReadsObjectsArraysAndScalars)
    {
        const auto v = JsonValue::Parse(R"({
            "id": "CVE-2023-39780",
            "severity": "high",
            "cvss": 8.8,
            "exploited": true,
            "models": ["RT-AX55", "RT-AX1800S"],
            "match": {"vendor": "ASUSTeK*"},
            "nothing": null
        })");
        ASSERT_TRUE(v);
        EXPECT_TRUE(v->IsObject());
        EXPECT_EQ((*v)["id"].AsString(), "CVE-2023-39780");
        EXPECT_DOUBLE_EQ((*v)["cvss"].AsNumber(), 8.8);
        EXPECT_TRUE((*v)["exploited"].AsBool());
        EXPECT_FALSE((*v)["missing"].AsBool(false));
        EXPECT_EQ((*v)["match"]["vendor"].AsString(), "ASUSTeK*");
        ASSERT_TRUE((*v)["models"].IsArray());
        EXPECT_EQ((*v)["models"].Items().size(), 2u);
        EXPECT_EQ((*v)["models"].Items()[1].AsString(), "RT-AX1800S");
        EXPECT_EQ((*v)["nothing"].type(), JsonValue::Type::Null);
        EXPECT_FALSE(v->Has("absent"));
    }

    TEST(Json, OneOrManyReadsAsAList)
    {
        const auto one = JsonValue::Parse(R"({"model": "RT-AX55*"})");
        const auto many = JsonValue::Parse(R"({"model": ["a", "b"]})");
        ASSERT_TRUE(one && many);
        EXPECT_EQ((*one)["model"].AsStringList(), (std::vector<std::string>{"RT-AX55*"}));
        EXPECT_EQ((*many)["model"].AsStringList(), (std::vector<std::string>{"a", "b"}));
        EXPECT_TRUE((*one)["absent"].AsStringList().empty());
    }

    TEST(Json, HandlesEscapesAndRejectsJunk)
    {
        const auto v = JsonValue::Parse(R"({"s": "a\"b\né"})");
        ASSERT_TRUE(v);
        EXPECT_EQ((*v)["s"].AsString(), "a\"b\n\xc3\xa9");
        EXPECT_FALSE(JsonValue::Parse("{"));
        EXPECT_FALSE(JsonValue::Parse("{\"a\": }"));
        EXPECT_FALSE(JsonValue::Parse("[1, 2"));
        EXPECT_FALSE(JsonValue::Parse("{} junk"));
        EXPECT_FALSE(JsonValue::Parse(""));
        EXPECT_TRUE(JsonValue::Parse("  {}  "));
        EXPECT_TRUE(JsonValue::Parse("[]"));
    }

    TEST(Json, QuoteEscapesWhatMustBe)
    {
        EXPECT_EQ(JsonQuote("a\"b\\c\n\x01"), "\"a\\\"b\\\\c\\n\\u0001\"");
        const auto back = JsonValue::Parse(JsonQuote("x\ty\"z\xc3\xa9"));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->AsString(), "x\ty\"z\xc3\xa9");
    }
}
