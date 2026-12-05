#include "Plugin.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        class Ping : public BulkHandler
        {
        public:
            std::string_view Verb() const override { return "PING"; }
            size_t FieldCount() const override { return 1; }
            BulkNext Handle(BulkSession&, const Fields&) override { return BulkNext::Continue; }
        };

        class Sample : public Plugin
        {
        public:
            std::string_view Id() const override { return "sample"; }
            void Contribute(PluginHost& host) override
            {
                host.AddVerb(std::make_unique<Ping>());
                host.AddVerb(std::make_unique<Ping>(), {[](const BulkServices&) { return false; }, "no"});
                host.AddService(*ParseServiceSpec("id=sample\nports=9999\n"));
            }
        };
    }

    TEST(Plugin, AddsItsVerbsAndServices)
    {
        ShareProtocol protocol;
        std::vector<ServiceSpec> services;
        PluginHost host{protocol, services};
        Sample().Contribute(host);
        EXPECT_NE(protocol.bulk.Find({"PING"}), nullptr);
        EXPECT_EQ(protocol.bulk.Find({"PONG"}), nullptr);
        ASSERT_EQ(services.size(), 1u);
        EXPECT_EQ(services[0].id, "sample");
    }

    TEST(Plugin, BuiltInPluginsOfferTheirVerbs)
    {
        ShareProtocol protocol;
        std::vector<ServiceSpec> services;
        PluginHost host{protocol, services};
        MakeExecPlugin()->Contribute(host);
        MakeUpdatePlugin()->Contribute(host);
        MakeGenPlugin()->Contribute(host);
        EXPECT_NE(protocol.bulk.Find({"CMDS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"EXEC", "a", "b", "c", "80", "24"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"SHOW", "1"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"SHOWSTOP"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"SHOWCTL", "pause"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"UPDATE", "10"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENCAPS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENSTATUS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GEN", "", "7b7d", "0"}), nullptr);
        EXPECT_EQ(protocol.bulk.Find({"GEN", "", "7b7d"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENSTART", "", "7b7d", "0"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENJOBS"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENATTACH", "x", "0"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENFETCH", "x", "0"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENCANCEL", "x"}), nullptr);
        EXPECT_NE(protocol.bulk.Find({"GENREMOVE", "x"}), nullptr);
        EXPECT_EQ(MakeGenPlugin()->Id(), "gen");
    }
}
