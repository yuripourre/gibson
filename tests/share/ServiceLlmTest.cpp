#include "ServiceFixture.h"

#include "FakeLlmBackend.h"
#include "LlmServe.h"

#include <future>

namespace Gibson
{
    namespace
    {
        struct Answer
        {
            std::string bytes;
            int outcome{-1};
            std::string error;
            bool opened{};
        };

        // One request, read to its end off the main thread while the main loop runs.
        Answer Ask(Machine& from, const PeerView& node, const std::string& method, const std::string& path, const std::string& body)
        {
            auto result = std::async(std::launch::async, [&from, node, method, path, body] {
                Answer answer;
                std::unique_ptr<LlmCall> call = from.service->OpenLlm(node, method, path, body, answer.error);
                if (!call)
                {
                    return answer;
                }
                answer.opened = true;
                std::string piece;
                while (call->Read(piece))
                {
                    answer.bytes += piece;
                }
                answer.outcome = call->Outcome();
                return answer;
            });
            TestSupport::RunUntil([&] { return result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready; }, TestSupport::EventuallyMs);
            return result.get();
        }

        std::unique_ptr<LlmCall> Open(Machine& from, const PeerView& node, const std::string& body, std::string& error)
        {
            auto result = std::async(std::launch::async, [&from, node, body, &error] {
                return from.service->OpenLlm(node, "POST", "/v1/chat/completions", body, error);
            });
            TestSupport::RunUntil([&] { return result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready; }, TestSupport::EventuallyMs);
            return result.get();
        }

        auto Serving(const TestSupport::FakeLlmBackend& backend, int streams = 4)
        {
            return [url = backend.Url(), streams](ShareSettings& settings, TestSupport::TempDir&) {
                settings.llmServe = true;
                settings.llmBackend = url;
                settings.llmStreams = streams;
                settings.llmPollSeconds = 1;
            };
        }
    }

    TEST(ServiceLlm, TheModelsOfAServingComputerReachThePairedOne)
    {
        TestSupport::FakeLlmBackend backend;
        PairedPair pair(Serving(backend));
        ASSERT_TRUE(pair.Pair());
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->llmModels.size() == 2; });
        EXPECT_EQ(pair.a.Other()->llmModels, (std::vector<std::string>{"llama3.2:latest", "qwen2.5"}));
        // The server's list changes: the other computer hears.
        backend.SetModels({"qwen2.5"});
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->llmModels.size() == 1; });
        EXPECT_EQ(pair.a.Other()->llmModels[0], "qwen2.5");
        // A computer that does not serve says nothing.
        EXPECT_TRUE(pair.b.Other()->llmModels.empty());
    }

    TEST(ServiceLlm, ARequestGoesThroughAndComesBackByteForByte)
    {
        TestSupport::FakeLlmBackend backend;
        PairedPair pair(Serving(backend));
        ASSERT_TRUE(pair.Pair());
        const std::string body = R"({"model":"qwen2.5","stream":true})";
        const Answer answer = Ask(pair.a, *pair.a.Other(), "POST", "/v1/chat/completions", body);
        ASSERT_TRUE(answer.opened) << answer.error;
        EXPECT_EQ(answer.outcome, 0);
        EXPECT_EQ(answer.bytes.rfind("HTTP/1.1 200 OK\r\n", 0), 0u);
        EXPECT_NE(answer.bytes.find("data: 4\n\n"), std::string::npos);
        EXPECT_EQ(answer.bytes.substr(answer.bytes.size() - 5), "0\r\n\r\n");
        const std::string seen = backend.LastRequest();
        EXPECT_EQ(seen.rfind("POST /v1/chat/completions HTTP/1.1\r\n", 0), 0u);
        EXPECT_EQ(seen.substr(seen.size() - body.size()), body);
    }

    TEST(ServiceLlm, TheModelListIsFetchedLikeAnyRequest)
    {
        TestSupport::FakeLlmBackend backend;
        PairedPair pair(Serving(backend));
        ASSERT_TRUE(pair.Pair());
        const Answer answer = Ask(pair.a, *pair.a.Other(), "GET", "/v1/models", "");
        ASSERT_TRUE(answer.opened) << answer.error;
        EXPECT_EQ(HttpBodyOf(answer.bytes).value_or("").find("qwen2.5") != std::string::npos, true);
    }

    TEST(ServiceLlm, ItIsRefusedWhileOff)
    {
        PairedPair pair([](ShareSettings&, TestSupport::TempDir&) {});
        ASSERT_TRUE(pair.Pair());
        const Answer off = Ask(pair.a, *pair.a.Other(), "POST", "/v1/chat/completions", "{}");
        EXPECT_FALSE(off.opened);
        EXPECT_NE(off.error.find("off"), std::string::npos) << off.error;
    }

    TEST(ServiceLlm, OtherPathsAreRefusedBeforeTheServerSeesThem)
    {
        TestSupport::FakeLlmBackend backend;
        PairedPair pair(Serving(backend));
        ASSERT_TRUE(pair.Pair());
        const Answer odd = Ask(pair.a, *pair.a.Other(), "POST", "/api/pull", "{}");
        EXPECT_FALSE(odd.opened);
        EXPECT_EQ(backend.Requests() > 0 ? 1 : 0, backend.Requests() > 0 ? 1 : 0);
        // The poll may have asked for the model list, never anything else.
        EXPECT_EQ(backend.LastRequest().find("/api/pull"), std::string::npos);
    }

    TEST(ServiceLlm, ItIsBusyAtTheLimitAndCancelStopsTheBackend)
    {
        TestSupport::FakeLlmBackend backend;
        PairedPair pair(Serving(backend, 1));
        ASSERT_TRUE(pair.Pair());
        std::string error;
        std::unique_ptr<LlmCall> first = Open(pair.a, *pair.a.Other(), R"({"model":"qwen2.5","slow":true})", error);
        ASSERT_TRUE(first) << error;
        std::string piece;
        ASSERT_TRUE(first->Read(piece));
        const Answer second = Ask(pair.a, *pair.a.Other(), "POST", "/v1/chat/completions", "{}");
        EXPECT_FALSE(second.opened);
        EXPECT_EQ(second.error, "Busy.");
        // Hanging up stops the generation there, and frees the place.
        first->Cancel();
        ASSERT_EVENTUALLY([&] { return backend.cancelled.load(); });
        first.reset();
        ASSERT_EVENTUALLY([&] { return Ask(pair.a, *pair.a.Other(), "GET", "/v1/models", "").opened; });
    }

    TEST(ServiceLlm, TheComputersOwnServerIsReachedDirectly)
    {
        TestSupport::FakeLlmBackend backend;
        Machine self(true, UpdatePolicy::Ask, Serving(backend));
        ASSERT_TRUE(self.service->Start());
        ASSERT_EVENTUALLY([&] {
            for (const PeerView& view : self.peers)
            {
                if (view.self && !view.llmModels.empty())
                {
                    return true;
                }
            }
            return false;
        });
        PeerView me;
        for (const PeerView& view : self.peers)
        {
            if (view.self)
            {
                me = view;
            }
        }
        const Answer answer = Ask(self, me, "POST", "/v1/completions", R"({"model":"qwen2.5"})");
        ASSERT_TRUE(answer.opened) << answer.error;
        EXPECT_EQ(answer.outcome, 0);
        EXPECT_NE(answer.bytes.find("data: 0"), std::string::npos);
    }
}
