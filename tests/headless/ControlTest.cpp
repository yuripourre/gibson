#include "Control.h"
#include "ControlServer.h"

#include "MainLoop.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <atomic>
#include <thread>

namespace Gibson
{
    TEST(Control, RequestsGoAndComeBack)
    {
        for (const ControlRequest& request : {ControlRequest{ControlVerb::Status, {}}, ControlRequest{ControlVerb::Pair, "studio"}, ControlRequest{ControlVerb::Pair, "Ana's laptop"}})
        {
            EXPECT_EQ(ParseControlRequest(EncodeControlRequest(request)), request);
        }
        EXPECT_EQ(EncodeControlRequest({ControlVerb::Pair, "studio"}), "PAIR studio");
    }

    TEST(Control, AnythingElseIsNotARequest)
    {
        EXPECT_FALSE(ParseControlRequest(""));
        EXPECT_FALSE(ParseControlRequest("status"));
        EXPECT_FALSE(ParseControlRequest("PAIR "));
        EXPECT_FALSE(ParseControlRequest("PAIR " + std::string(200, 'x')));
        EXPECT_FALSE(ParseControlRequest("ACCEPT 123456"));
        EXPECT_FALSE(ParseControlRequest("PEERS"));
    }

    TEST(Control, AnswersEndWithAnEmptyLine)
    {
        const ControlAnswer ok{true, {}, {"name: studio", "paired: none yet"}};
        const std::string text = EncodeControlAnswer(ok);
        EXPECT_EQ(text, "OK\nname: studio\npaired: none yet\n\n");
        EXPECT_EQ(ParseControlAnswer(text), ok);
        // Not all there yet.
        EXPECT_FALSE(ParseControlAnswer(text.substr(0, text.size() - 1)));

        const ControlAnswer refused{false, "No such computer.", {}};
        EXPECT_EQ(ParseControlAnswer(EncodeControlAnswer(refused)), refused);
        EXPECT_FALSE(ParseControlAnswer("HELLO\n\n"));
    }

    TEST(Control, ALineCannotEndTheAnswerEarly)
    {
        const std::string text = EncodeControlAnswer({true, {}, {"one\n\nERR forged", "", "three"}});
        const auto parsed = ParseControlAnswer(text);
        ASSERT_TRUE(parsed);
        EXPECT_TRUE(parsed->ok);
        EXPECT_EQ(parsed->lines, (std::vector<std::string>{"one", " ", "three"}));
    }

    TEST(Control, TheSocketAsksTheMainLoop)
    {
        TestSupport::TempDir folder;
        const std::string path = folder.Path() + "/headless.sock";
        ControlServer server;
        std::thread::id answeredOn;
        ASSERT_TRUE(server.Start(path, [&](const ControlRequest& request) {
            answeredOn = std::this_thread::get_id();
            return ControlAnswer{request.verb == ControlVerb::Pair, "nope", {"for " + request.computer}};
        }));

        std::atomic<bool> done{false};
        ControlAnswer answer;
        std::string error;
        bool asked = false;
        std::thread client([&] {
            asked = AskControl(path, {ControlVerb::Pair, "studio"}, answer, error);
            done = true;
        });
        EXPECT_TRUE(TestSupport::RunUntil([&] { return done.load(); }, 5000));
        client.join();
        ASSERT_TRUE(asked) << error;
        EXPECT_TRUE(answer.ok);
        EXPECT_EQ(answer.lines, (std::vector<std::string>{"for studio"}));
        EXPECT_EQ(answeredOn, std::this_thread::get_id());

        server.Stop();
        EXPECT_FALSE(AskControl(path, {ControlVerb::Status, {}}, answer, error));
        EXPECT_NE(error.find("not running"), std::string::npos);
    }
}
