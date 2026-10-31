#include "BuiltinProtocol.h"

#include "handlers/ConnectionHandlers.h"
#include "handlers/FileHandlers.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        class PingHandler : public BulkHandler
        {
        public:
            std::string_view Verb() const override { return "PING"; }
            size_t FieldCount() const override { return 1; }
            BulkNext Handle(BulkSession&, const Fields&) override { return BulkNext::Continue; }
        };

        class SilentHandler : public ControlHandler
        {
        public:
            std::string_view Verb() const override { return "SILENT"; }
            void Handle(ControlSession&, const Fields&) override {}
        };
    }

    TEST(BulkRouter, FindsAHandlerByVerbAndFieldCount)
    {
        BulkRouter router;
        router.Add(std::make_unique<ListHandler>());
        router.Add(std::make_unique<PingHandler>());
        EXPECT_NE(router.Find({"LIST", "folder"}), nullptr);
        EXPECT_NE(router.Find({"PING"}), nullptr);
    }

    TEST(BulkRouter, RefusesUnknownVerbsAndWrongFieldCounts)
    {
        BulkRouter router;
        router.Add(std::make_unique<ListHandler>());
        EXPECT_EQ(router.Find({}), nullptr);
        EXPECT_EQ(router.Find({"DELETE", "x"}), nullptr);
        EXPECT_EQ(router.Find({"LIST"}), nullptr);
        EXPECT_EQ(router.Find({"LIST", "a", "b"}), nullptr);
    }

    TEST(ControlRouter, FindsByVerbAndIgnoresTheRest)
    {
        ControlRouter router;
        router.Add(std::make_unique<SilentHandler>());
        EXPECT_NE(router.Find("SILENT"), nullptr);
        EXPECT_EQ(router.Find("OTHER"), nullptr);
    }

    TEST(ConnectionRouter, UnknownVerbsGoToTheFallbackWhichNeedsPairing)
    {
        const std::string name = "me";
        ConnectionRouter router;
        router.Add(std::make_unique<HelloHandler>(name));
        EXPECT_EQ(router.Find("ANYTHING"), nullptr);

        BulkRouter bulk;
        // The fallback is the bulk handler; any handler with an empty verb will do here.
        class Fallback : public ConnectionHandler
        {
        public:
            std::string_view Verb() const override { return ""; }
            void Handle(ConnectionSession&, Fields) override {}
        };
        router.SetFallback(std::make_unique<Fallback>());
        ConnectionHandler* found = router.Find("ANYTHING");
        ASSERT_NE(found, nullptr);
        EXPECT_TRUE(found->NeedsPairing());
    }

    TEST(ConnectionRouter, HelloAndPairAreOpenToStrangers)
    {
        const std::string name = "me";
        ConnectionRouter router;
        router.Add(std::make_unique<HelloHandler>(name));
        ConnectionHandler* hello = router.Find("HELLO");
        ASSERT_NE(hello, nullptr);
        EXPECT_FALSE(hello->NeedsPairing());
    }
}
