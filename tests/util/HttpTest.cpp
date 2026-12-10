#include "Http.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ParseHttpRequest, ReadsTheLineQueryAndHeaders)
    {
        const auto request = ParseHttpRequest("GET /ws?session=gibson-cmd-1&cols=80 HTTP/1.1\r\nHost: pc:47616\r\nCookie: a=b\r\n\r\n");
        ASSERT_TRUE(request);
        EXPECT_EQ(request->method, "GET");
        EXPECT_EQ(request->path, "/ws");
        EXPECT_EQ(request->query.at("session"), "gibson-cmd-1");
        EXPECT_EQ(request->query.at("cols"), "80");
        EXPECT_EQ(request->headers.at("host"), "pc:47616");
    }

    TEST(ParseHttpRequest, RefusesTraversalAndOddInput)
    {
        EXPECT_FALSE(ParseHttpRequest("GET /../etc/passwd HTTP/1.1\r\n\r\n"));
        EXPECT_FALSE(ParseHttpRequest("GET /%2e%2e/x HTTP/1.1\r\n\r\n"));
        EXPECT_FALSE(ParseHttpRequest("DELETE / HTTP/1.1\r\n\r\n"));
        EXPECT_FALSE(ParseHttpRequest("GET x HTTP/1.1\r\n\r\n"));
        EXPECT_FALSE(ParseHttpRequest("GET / SPDY/3\r\n\r\n"));
        EXPECT_FALSE(ParseHttpRequest("GET / HTTP/1.1\r\nno colon here\r\n\r\n"));
        EXPECT_FALSE(ParseHttpRequest(std::string("GET / HTTP/1.1\r\nX: ") + std::string(MaxHeaderBytes, 'a') + "\r\n\r\n"));
    }

    TEST(HeaderEnd, FindsTheBlankLine)
    {
        EXPECT_EQ(HeaderEnd("GET / HTTP/1.1\r\nA: b\r\n"), std::string::npos);
        EXPECT_EQ(HeaderEnd("GET / HTTP/1.1\r\n\r\nbody"), 18u);
    }

    TEST(HttpResponse, HasLengthAndNoCaching)
    {
        const std::string response = HttpResponse(404, "text/plain", "nope");
        EXPECT_EQ(response.rfind("HTTP/1.1 404 Not Found\r\n", 0), 0u);
        EXPECT_NE(response.find("Content-Length: 4\r\n"), std::string::npos);
        EXPECT_NE(response.find("Cache-Control: no-store"), std::string::npos);
        EXPECT_EQ(response.substr(response.size() - 4), "nope");
    }

    TEST(CookieValue, PicksOneOfSeveral)
    {
        EXPECT_EQ(CookieValue("a=1; gibson_web=abc; b=2", "gibson_web"), "abc");
        EXPECT_EQ(CookieValue("a=1", "gibson_web"), "");
        EXPECT_EQ(CookieValue("xgibson_web=1", "gibson_web"), "");
    }

    TEST(HttpHelpers, ContentLengthAndExpect)
    {
        auto request = ParseHttpRequest("POST /v1/x HTTP/1.1\r\nContent-Length: 42\r\nExpect: 100-Continue\r\n\r\n");
        ASSERT_TRUE(request);
        EXPECT_EQ(ContentLength(*request), 42u);
        EXPECT_TRUE(ExpectsContinue(*request));
        request = ParseHttpRequest("POST /v1/x HTTP/1.1\r\nContent-Length: 4x\r\n\r\n");
        ASSERT_TRUE(request);
        EXPECT_FALSE(ContentLength(*request));
        EXPECT_FALSE(ExpectsContinue(*request));
        request = ParseHttpRequest("POST /v1/x HTTP/1.1\r\n\r\n");
        EXPECT_FALSE(ContentLength(*request));
    }
}
