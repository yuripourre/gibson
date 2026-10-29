#include "Uris.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(HostOf, ShowsTheHostWithoutWww)
    {
        EXPECT_EQ(HostOf("https://www.example.com/path?q=1"), "example.com");
        EXPECT_EQ(HostOf("http://news.ycombinator.com"), "news.ycombinator.com");
    }

    TEST(HostOf, FallsBackToTheAddress)
    {
        EXPECT_EQ(HostOf("mailto:someone@example.com"), "mailto:someone@example.com");
        EXPECT_EQ(HostOf("not a url"), "not a url");
    }

    TEST(NormalizeUrl, AddsHttpsWhenThereIsNoScheme)
    {
        EXPECT_EQ(NormalizeUrl("example.com"), "https://example.com");
        EXPECT_EQ(NormalizeUrl("http://example.com"), "http://example.com");
        EXPECT_EQ(NormalizeUrl("mailto:a@b.c"), "mailto:a@b.c");
    }

    TEST(ExpandHome, ReplacesTheTilde)
    {
        EXPECT_EQ(ExpandHome("~/Music", "/home/someone"), "/home/someone/Music");
        EXPECT_EQ(ExpandHome("~", "/home/someone"), "/home/someone");
        EXPECT_EQ(ExpandHome("/etc", "/home/someone"), "/etc");
        EXPECT_EQ(ExpandHome("", "/home/someone"), "");
    }
}
