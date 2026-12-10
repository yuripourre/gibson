#include "LlmRequest.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        HttpRequest Request(const std::string& headers)
        {
            return *ParseHttpRequest("POST /v1/chat/completions HTTP/1.1\r\n" + headers + "\r\n");
        }
    }

    TEST(LlmRequest, TheModelIsTheBodysModel)
    {
        EXPECT_EQ(ModelOf(R"({"model":"llama3.2","messages":[]})"), "llama3.2");
        EXPECT_FALSE(ModelOf(R"({"messages":[]})"));
        EXPECT_FALSE(ModelOf(R"({"model":5})"));
        EXPECT_FALSE(ModelOf(R"({"model":""})"));
        EXPECT_FALSE(ModelOf(R"([1])"));
        EXPECT_FALSE(ModelOf("nope"));
    }

    TEST(LlmRequest, OnlyProgramsOnThisComputerMayAsk)
    {
        EXPECT_TRUE(FromLocalClient(Request("Host: 127.0.0.1:47617\r\n"), 47617));
        EXPECT_TRUE(FromLocalClient(Request("Host: localhost:47617\r\n"), 47617));
        EXPECT_TRUE(FromLocalClient(Request("Host: [::1]:47617\r\n"), 47617));
        // A rebound name, another port, no Host, or a web page (it sends an Origin).
        EXPECT_FALSE(FromLocalClient(Request("Host: evil.example:47617\r\n"), 47617));
        EXPECT_FALSE(FromLocalClient(Request("Host: 127.0.0.1:1\r\n"), 47617));
        EXPECT_FALSE(FromLocalClient(Request(""), 47617));
        EXPECT_FALSE(FromLocalClient(Request("Host: localhost:47617\r\nOrigin: https://evil.example\r\n"), 47617));
    }

    TEST(LlmRequest, ErrorsHaveOpenAisShape)
    {
        const std::string response = LlmErrorResponse(404, "No \"x\".", "invalid_request_error", "model_not_found");
        EXPECT_EQ(response.rfind("HTTP/1.1 404 Not Found\r\n", 0), 0u);
        EXPECT_NE(response.find(R"({"error":{"message":"No \"x\".","type":"invalid_request_error","code":"model_not_found"}})"), std::string::npos);
        EXPECT_NE(LlmErrorResponse(503, "m", "t", "c", {{"Retry-After", "5"}}).find("Retry-After: 5\r\n"), std::string::npos);
    }
}
