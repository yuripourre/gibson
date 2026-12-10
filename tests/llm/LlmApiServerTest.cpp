#include "LlmApiServer.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

namespace Gibson
{
    namespace
    {
        PeerView Node(const std::string& name, std::vector<std::string> models, bool self = false)
        {
            PeerView view;
            view.fingerprint = "fp-" + name;
            view.name = name;
            view.self = self;
            view.paired = true;
            view.state = PeerState::Online;
            view.llmModels = std::move(models);
            return view;
        }

        // A canned answer, delivered piece by piece.
        class FakeCall : public LlmCall
        {
        public:
            FakeCall(std::vector<std::string> pieces, int outcome, bool hang = false)
                : m_pieces{std::move(pieces)}
                , m_outcome{outcome}
                , m_hang{hang}
            {
            }
            bool Read(std::string& bytes) override
            {
                if (m_next < m_pieces.size())
                {
                    bytes = m_pieces[m_next++];
                    return true;
                }
                while (m_hang && !m_cancelled)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                return false;
            }
            int Outcome() const override { return m_cancelled ? 1 : m_outcome; }
            void Cancel() override
            {
                m_cancelled = true;
                if (cancelledFlag)
                {
                    *cancelledFlag = true;
                }
            }
            std::atomic<bool>* cancelledFlag{};

        private:
            std::vector<std::string> m_pieces;
            size_t m_next{};
            int m_outcome;
            bool m_hang;
            std::atomic<bool> m_cancelled{false};
        };

        // One HTTP exchange over a real socket to 127.0.0.1:port; the whole reply until the server closes.
        std::string Talk(uint16_t port, const std::string& request, bool closeAfterFirstByte = false)
        {
            g_autoptr(GSocketClient) client = g_socket_client_new();
            g_socket_client_set_timeout(client, 10);
            g_autoptr(GSocketConnection) connection = g_socket_client_connect_to_host(client, "127.0.0.1", port, nullptr, nullptr);
            if (connection == nullptr)
            {
                return "NOCONNECT";
            }
            GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
            g_output_stream_write_all(out, request.data(), request.size(), nullptr, nullptr, nullptr);
            GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
            std::string reply;
            char buffer[4096];
            while (true)
            {
                const gssize got = g_input_stream_read(in, buffer, sizeof(buffer), nullptr, nullptr);
                if (got <= 0)
                {
                    break;
                }
                reply.append(buffer, static_cast<size_t>(got));
                if (closeAfterFirstByte)
                {
                    break;
                }
            }
            return reply;
        }

        std::string Post(uint16_t port, const std::string& body, const std::string& extraHeaders = "", const std::string& host = "")
        {
            return "POST /v1/chat/completions HTTP/1.1\r\nHost: " + (host.empty() ? "127.0.0.1:" + std::to_string(port) : host) +
                "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n" + extraHeaders + "\r\n" + body;
        }

        std::string Get(uint16_t port, const std::string& path)
        {
            return "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n\r\n";
        }

        struct Harness
        {
            std::vector<PeerView> peers;
            std::map<std::string, std::vector<std::string>> script;
            std::map<std::string, int> outcomes;
            std::vector<std::string> opened;
            std::atomic<bool> cancelled{false};
            bool hang{};
            bool peersFail{};
            std::mutex lock;
            std::unique_ptr<LlmApiServer> server;

            Harness()
            {
                LlmApiSources sources;
                sources.peers = [this]() -> std::optional<std::vector<PeerView>> {
                    if (peersFail)
                    {
                        return std::nullopt;
                    }
                    return peers;
                };
                sources.open = [this](const PeerView& node, const std::string&, const std::string&, const std::string&,
                                   std::string& error) -> std::unique_ptr<LlmCall> {
                    {
                        std::lock_guard<std::mutex> guard(lock);
                        opened.push_back(node.name);
                    }
                    const auto pieces = script.find(node.name);
                    if (pieces == script.end())
                    {
                        error = "Could not connect.";
                        return nullptr;
                    }
                    const auto outcome = outcomes.find(node.name);
                    auto call = std::make_unique<FakeCall>(pieces->second, outcome == outcomes.end() ? 0 : outcome->second, hang);
                    call->cancelledFlag = &cancelled;
                    return call;
                };
                server = std::make_unique<LlmApiServer>(std::move(sources), 0);
                EXPECT_TRUE(server->Start());
            }
            uint16_t Port() const { return server->Port(); }
        };
    }

    TEST(LlmApiServer, AnswersTheModelListFromEveryComputer)
    {
        Harness h;
        h.peers = {Node("lab", {"a"}), Node("me", {"b"}, true)};
        const std::string reply = Talk(h.Port(), Get(h.Port(), "/v1/models"));
        EXPECT_EQ(reply.rfind("HTTP/1.1 200 OK\r\n", 0), 0u);
        EXPECT_NE(reply.find(R"("id":"a")"), std::string::npos);
        EXPECT_NE(reply.find(R"("id":"b")"), std::string::npos);
    }

    TEST(LlmApiServer, ForwardsTheAnswerByteForByte)
    {
        Harness h;
        h.peers = {Node("lab", {"m"})};
        h.script["lab"] = {"HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n", "data: 1\n\n", "data: [DONE]\n\n"};
        const std::string reply = Talk(h.Port(), Post(h.Port(), R"({"model":"m"})"));
        EXPECT_EQ(reply, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\ndata: 1\n\ndata: [DONE]\n\n");
    }

    TEST(LlmApiServer, ARequestThatCameBeforeTheBodyGetsItsContinue)
    {
        Harness h;
        h.peers = {Node("lab", {"m"})};
        h.script["lab"] = {"HTTP/1.1 204 No Content\r\n\r\n"};
        const std::string reply = Talk(h.Port(), Post(h.Port(), R"({"model":"m"})", "Expect: 100-continue\r\n"));
        EXPECT_EQ(reply.rfind("HTTP/1.1 100 Continue\r\n\r\n", 0), 0u);
        EXPECT_NE(reply.find("204 No Content"), std::string::npos);
    }

    TEST(LlmApiServer, ANodeThatFailsBeforeAnyByteIsSkipped)
    {
        Harness h;
        h.peers = {Node("a", {"m"}), Node("b", {"m"})};
        // "a" cannot be reached at all; "b" answers after "c" would have said nothing.
        h.script["b"] = {"HTTP/1.1 200 OK\r\n\r\nok"};
        const std::string reply = Talk(h.Port(), Post(h.Port(), R"({"model":"m"})"));
        EXPECT_EQ(reply, "HTTP/1.1 200 OK\r\n\r\nok");
        EXPECT_EQ(h.opened.size(), 2u);
    }

    TEST(LlmApiServer, ANodeThatSaidNothingIsSkippedButOneThatBrokeMidwayIsNot)
    {
        Harness silent;
        silent.peers = {Node("a", {"m"}), Node("b", {"m"})};
        silent.script["a"] = {};
        silent.outcomes["a"] = 2;
        silent.script["b"] = {"HTTP/1.1 200 OK\r\n\r\nfrom b"};
        EXPECT_EQ(Talk(silent.Port(), Post(silent.Port(), R"({"model":"m"})")), "HTTP/1.1 200 OK\r\n\r\nfrom b");

        Harness broke;
        broke.peers = {Node("a", {"m"}), Node("b", {"m"})};
        broke.script["a"] = {"HTTP/1.1 200 OK\r\n\r\npart"};
        broke.outcomes["a"] = 1;
        broke.script["b"] = {"HTTP/1.1 200 OK\r\n\r\nfrom b"};
        EXPECT_EQ(Talk(broke.Port(), Post(broke.Port(), R"({"model":"m"})")), "HTTP/1.1 200 OK\r\n\r\npart");
        EXPECT_EQ(broke.opened.size(), 1u);
    }

    TEST(LlmApiServer, NoComputerForTheModelIs404AndEveryOneFailingIs503)
    {
        Harness h;
        h.peers = {Node("a", {"m"})};
        const std::string missing = Talk(h.Port(), Post(h.Port(), R"({"model":"other"})"));
        EXPECT_EQ(missing.rfind("HTTP/1.1 404", 0), 0u);
        EXPECT_NE(missing.find("model_not_found"), std::string::npos);
        // "a" serves it but cannot be reached.
        const std::string down = Talk(h.Port(), Post(h.Port(), R"({"model":"m"})"));
        EXPECT_EQ(down.rfind("HTTP/1.1 503", 0), 0u);
        EXPECT_NE(down.find("Retry-After: 5"), std::string::npos);
        h.peersFail = true;
        EXPECT_EQ(Talk(h.Port(), Post(h.Port(), R"({"model":"m"})")).rfind("HTTP/1.1 503", 0), 0u);
    }

    TEST(LlmApiServer, ANodeCanBeChosenByHeader)
    {
        Harness h;
        h.peers = {Node("a", {"m"}), Node("b", {"m"})};
        h.script["a"] = {"HTTP/1.1 200 OK\r\n\r\nA"};
        h.script["b"] = {"HTTP/1.1 200 OK\r\n\r\nB"};
        for (int i = 0; i < 3; ++i)
        {
            EXPECT_EQ(Talk(h.Port(), Post(h.Port(), R"({"model":"m"})", "X-Gibson-Node: b\r\n")), "HTTP/1.1 200 OK\r\n\r\nB");
        }
        EXPECT_EQ(Talk(h.Port(), Post(h.Port(), R"({"model":"m"})", "X-Gibson-Node: nobody\r\n")).rfind("HTTP/1.1 404", 0), 0u);
    }

    TEST(LlmApiServer, RefusesWhatIsNotFromThisComputerOrNotARequest)
    {
        Harness h;
        h.peers = {Node("a", {"m"})};
        EXPECT_EQ(Talk(h.Port(), Post(h.Port(), R"({"model":"m"})", "", "evil.example:80")).rfind("HTTP/1.1 403", 0), 0u);
        EXPECT_EQ(Talk(h.Port(), Post(h.Port(), R"({"model":"m"})", "Origin: https://evil.example\r\n")).rfind("HTTP/1.1 403", 0), 0u);
        EXPECT_EQ(Talk(h.Port(), Post(h.Port(), "not json")).rfind("HTTP/1.1 400", 0), 0u);
        EXPECT_EQ(Talk(h.Port(), Get(h.Port(), "/v1/other")).rfind("HTTP/1.1 404", 0), 0u);
        EXPECT_EQ(Talk(h.Port(), "POST /v1/chat/completions HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(h.Port()) + "\r\n\r\n").rfind("HTTP/1.1 411", 0), 0u);
        EXPECT_EQ(Talk(h.Port(), "POST /v1/chat/completions HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(h.Port()) +
                                     "\r\nContent-Length: 999999999\r\n\r\n").rfind("HTTP/1.1 413", 0), 0u);
        EXPECT_EQ(Talk(h.Port(), "garbage\r\n\r\n").rfind("HTTP/1.1 400", 0), 0u);
        EXPECT_EQ(h.opened.size(), 0u);
    }

    TEST(LlmApiServer, AClientThatHangsUpStopsTheCall)
    {
        Harness h;
        h.peers = {Node("a", {"m"})};
        h.script["a"] = {"HTTP/1.1 200 OK\r\n\r\nfirst"};
        h.hang = true;
        Talk(h.Port(), Post(h.Port(), R"({"model":"m"})"), true);
        for (int i = 0; i < 200 && !h.cancelled; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        EXPECT_TRUE(h.cancelled);
    }

    TEST(LlmApiServer, StopCancelsWhatIsStreaming)
    {
        Harness h;
        h.peers = {Node("a", {"m"})};
        h.script["a"] = {"HTTP/1.1 200 OK\r\n\r\nfirst"};
        h.hang = true;
        std::thread client([&] { Talk(h.Port(), Post(h.Port(), R"({"model":"m"})")); });
        for (int i = 0; i < 200 && h.opened.empty(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        h.server->Stop();
        EXPECT_TRUE(h.cancelled);
        client.join();
    }

    TEST(LlmApiServer, ABusyNodeWaitsForAFreePlaceThenGoesElsewhere)
    {
        Harness h;
        h.peers = {Node("a", {"m"})};
        h.script["a"] = {"HTTP/1.1 200 OK\r\n\r\nyes"};
        // Five at once against a cap of four: all five are answered.
        std::vector<std::thread> clients;
        std::atomic<int> answered{0};
        for (int i = 0; i < 5; ++i)
        {
            clients.emplace_back([&] {
                if (Talk(h.Port(), Post(h.Port(), R"({"model":"m"})")) == "HTTP/1.1 200 OK\r\n\r\nyes")
                {
                    ++answered;
                }
            });
        }
        for (std::thread& client : clients)
        {
            client.join();
        }
        EXPECT_EQ(answered, 5);
    }

    TEST(LlmApiServer, ThePortTakenIsReportedNotHidden)
    {
        Harness h;
        LlmApiSources none;
        LlmApiServer second(std::move(none), h.Port());
        EXPECT_FALSE(second.Start());
    }
}
