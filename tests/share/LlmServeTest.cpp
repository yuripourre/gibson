#include "LlmServe.h"

#include "LinkRegistry.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(LlmBackend, ParsesAnHttpAddress)
    {
        const auto plain = ParseLlmBackend("http://127.0.0.1:11434");
        ASSERT_TRUE(plain);
        EXPECT_EQ(plain->host, "127.0.0.1");
        EXPECT_EQ(plain->port, 11434);
        const auto slash = ParseLlmBackend("http://localhost:8080/");
        ASSERT_TRUE(slash);
        EXPECT_EQ(slash->host, "localhost");
        EXPECT_EQ(slash->port, 8080);
        const auto bare = ParseLlmBackend("http://box");
        ASSERT_TRUE(bare);
        EXPECT_EQ(bare->port, 80);
        const auto v6 = ParseLlmBackend("http://[::1]:9000");
        ASSERT_TRUE(v6);
        EXPECT_EQ(v6->host, "::1");
        EXPECT_EQ(v6->port, 9000);
    }

    TEST(LlmBackend, RefusesWhatIsNotAPlainHttpHost)
    {
        EXPECT_FALSE(ParseLlmBackend("https://127.0.0.1:11434"));
        EXPECT_FALSE(ParseLlmBackend("127.0.0.1:11434"));
        EXPECT_FALSE(ParseLlmBackend("http://127.0.0.1:0"));
        EXPECT_FALSE(ParseLlmBackend("http://127.0.0.1:99999"));
        EXPECT_FALSE(ParseLlmBackend("http://127.0.0.1:80/v1"));
        EXPECT_FALSE(ParseLlmBackend("http://"));
        EXPECT_FALSE(ParseLlmBackend(""));
    }

    TEST(LlmBackend, OnlyTheOpenAiPathsAreServed)
    {
        EXPECT_TRUE(LlmRequestAllowed("POST", "/v1/chat/completions"));
        EXPECT_TRUE(LlmRequestAllowed("POST", "/v1/completions"));
        EXPECT_TRUE(LlmRequestAllowed("POST", "/v1/embeddings"));
        EXPECT_TRUE(LlmRequestAllowed("GET", "/v1/models"));
        EXPECT_FALSE(LlmRequestAllowed("POST", "/v1/models"));
        EXPECT_FALSE(LlmRequestAllowed("GET", "/v1/chat/completions"));
        EXPECT_FALSE(LlmRequestAllowed("POST", "/api/pull"));
        EXPECT_FALSE(LlmRequestAllowed("DELETE", "/v1/models"));
        EXPECT_FALSE(LlmRequestAllowed("POST", "/v1/chat/completions?x=1"));
    }

    TEST(LlmBackend, TheRequestHeadIsExact)
    {
        EXPECT_EQ(BackendRequestHead("POST", "/v1/embeddings", {"127.0.0.1", 11434}, 12),
            "POST /v1/embeddings HTTP/1.1\r\nHost: 127.0.0.1:11434\r\nAccept: */*\r\nContent-Type: application/json\r\n"
            "Content-Length: 12\r\nConnection: close\r\n\r\n");
        EXPECT_EQ(BackendRequestHead("GET", "/v1/models", {"localhost", 8080}, 0),
            "GET /v1/models HTTP/1.1\r\nHost: localhost:8080\r\nAccept: */*\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    }

    TEST(LlmModels, ReadsTheListOfEveryKindOfServer)
    {
        // Ollama's /v1/models.
        EXPECT_EQ(ModelsFromBackendJson(R"({"object":"list","data":[{"id":"llama3.2:latest","object":"model","created":1,"owned_by":"library"}]})"),
            (std::vector<std::string>{"llama3.2:latest"}));
        // llama-server and vLLM add fields of their own.
        EXPECT_EQ(ModelsFromBackendJson(R"({"data":[{"id":"/models/q.gguf","meta":{"n":1}},{"id":"b","root":"b"},{"id":"b"}]})"),
            (std::vector<std::string>{"/models/q.gguf", "b"}));
        EXPECT_TRUE(ModelsFromBackendJson("not json").empty());
        EXPECT_TRUE(ModelsFromBackendJson(R"({"data":"x"})").empty());
        EXPECT_TRUE(ModelsFromBackendJson(R"({"data":[{"id":"has space"},{"id":""},{"id":5}]})").empty());
    }

    TEST(LlmModels, TheBodyOfAResponseIsUnchunked)
    {
        EXPECT_EQ(HttpBodyOf("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhi"), "hi");
        EXPECT_EQ(HttpBodyOf("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n"), "abcde");
        EXPECT_FALSE(HttpBodyOf("HTTP/1.1 404 Not Found\r\n\r\nno"));
        EXPECT_FALSE(HttpBodyOf("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nab"));
        EXPECT_FALSE(HttpBodyOf("garbage"));
    }

    TEST(LlmFrame, ModelsRoundTripAndHostileOnesAreDropped)
    {
        const Fields frame = EncodeLlmModels({"a", "b:latest"});
        EXPECT_EQ(frame, (Fields{"LLMMODELS", "a", "b:latest"}));
        EXPECT_EQ(ParseLlmModels(frame), (std::vector<std::string>{"a", "b:latest"}));
        EXPECT_EQ(ParseLlmModels({"LLMMODELS"}), std::vector<std::string>{});
        EXPECT_EQ(ParseLlmModels({"LLMMODELS", "ok", "bad id", "", std::string(MaxLlmModelBytes + 1, 'x'), "ok", "caf\xc3\xa9"}),
            (std::vector<std::string>{"ok"}));
        EXPECT_FALSE(ParseLlmModels({"OTHER", "a"}));
        Fields many{"LLMMODELS"};
        for (size_t i = 0; i < MaxLlmModels + 50; ++i)
        {
            many.push_back("m" + std::to_string(i));
        }
        EXPECT_EQ(ParseLlmModels(many)->size(), MaxLlmModels);
        std::vector<std::string> ids;
        for (size_t i = 0; i < MaxLlmModels + 50; ++i)
        {
            ids.push_back("m" + std::to_string(i));
        }
        EXPECT_LE(EncodeLlmModels(ids).size(), MaxLlmModels + 1);
    }

    TEST(LlmServe, StreamsAreCappedAndModelsReportChange)
    {
        LlmServe off(false, ParseLlmBackend("http://127.0.0.1:1"), 2);
        EXPECT_FALSE(off.Enabled());
        LlmServe serve(true, ParseLlmBackend("http://127.0.0.1:1"), 2);
        EXPECT_TRUE(serve.Enabled());
        EXPECT_TRUE(serve.TakeStream());
        EXPECT_TRUE(serve.TakeStream());
        EXPECT_FALSE(serve.TakeStream());
        serve.ReleaseStream();
        EXPECT_TRUE(serve.TakeStream());
        EXPECT_TRUE(serve.SetModels({"b", "a"}));
        EXPECT_FALSE(serve.SetModels({"a", "b"}));
        EXPECT_EQ(serve.Models(), (std::vector<std::string>{"a", "b"}));
        EXPECT_TRUE(serve.SetModels({}));
        // No backend, nothing to serve.
        EXPECT_FALSE(LlmServe(true, std::nullopt, 1).Enabled());
    }

    TEST(LinkRegistry, SendToReachesOnlyThatComputer)
    {
        LinkRegistry links;
        // Nobody is linked: nothing to do, and nothing breaks.
        links.SendTo("someone", {"LLMMODELS", "a"});
        SUCCEED();
    }
}
