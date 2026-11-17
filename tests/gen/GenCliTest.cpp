#include "GenCli.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        std::optional<GenCommandLine> Parse(std::vector<std::string> args)
        {
            std::string error;
            return ParseGenCommandLine(args, error);
        }

        std::string ErrorOf(std::vector<std::string> args)
        {
            std::string error;
            EXPECT_FALSE(ParseGenCommandLine(args, error));
            return error;
        }

        const std::vector<ApiPeer> Peers{
            {"studio", "ab12" + std::string(60, '0'), true, "192.168.1.20", 40211},
            {"Laptop", "ab34" + std::string(60, '1'), false, "", 0},
            {"studio 2", "cd56" + std::string(60, '2'), true, "192.168.1.21", 40212},
        };
    }

    TEST(GenCli, ReadsStatus)
    {
        const auto status = Parse({"status", "--peer", "studio"});
        ASSERT_TRUE(status);
        EXPECT_EQ(status->verb, GenCommandLine::Verb::Status);
        EXPECT_EQ(status->peer, "studio");
        EXPECT_FALSE(status->json);
        EXPECT_TRUE(Parse({"status", "--peer", "studio", "--json"})->json);
        EXPECT_EQ(ErrorOf({"status"}), "--peer is needed");
        EXPECT_EQ(ErrorOf({"status", "--peer", "x", "--spec", "a.json"}), "unexpected --spec");
    }

    TEST(GenCli, ReadsEachCommand)
    {
        const auto peers = Parse({"peers", "--json"});
        ASSERT_TRUE(peers);
        EXPECT_EQ(peers->verb, GenCommandLine::Verb::Peers);
        EXPECT_TRUE(peers->json);

        const auto caps = Parse({"caps", "--peer", "studio"});
        ASSERT_TRUE(caps);
        EXPECT_EQ(caps->verb, GenCommandLine::Verb::Caps);
        EXPECT_EQ(caps->peer, "studio");

        const auto run = Parse({"run", "--peer", "studio", "--spec", "s.json", "--input", "a.png", "--input", "b.wav", "--out", "o", "--label", "fire wall"});
        ASSERT_TRUE(run);
        EXPECT_EQ(run->verb, GenCommandLine::Verb::Run);
        EXPECT_EQ(run->spec, "s.json");
        EXPECT_EQ(run->inputs, (std::vector<std::string>{"a.png", "b.wav"}));
        EXPECT_EQ(run->out, "o");
        EXPECT_EQ(run->label, "fire wall");

        EXPECT_EQ(Parse({})->verb, GenCommandLine::Verb::Help);
        EXPECT_EQ(Parse({"--help"})->verb, GenCommandLine::Verb::Help);
    }

    TEST(GenCli, SaysWhatIsMissingOrWrong)
    {
        EXPECT_EQ(ErrorOf({"make"}), "unknown command: make");
        EXPECT_EQ(ErrorOf({"caps"}), "--peer is needed");
        EXPECT_EQ(ErrorOf({"caps", "--peer"}), "--peer needs a value");
        EXPECT_EQ(ErrorOf({"run", "--peer", "x", "--spec", "s.json"}), "run needs --spec and --out");
        EXPECT_EQ(ErrorOf({"peers", "--peer", "x"}), "unexpected --peer");
        EXPECT_EQ(ErrorOf({"caps", "--peer", "x", "--json"}), "unexpected --json");
        EXPECT_EQ(ErrorOf({"caps", "--peer", "x", "--spec", "s"}), "unexpected --spec");
    }

    TEST(GenCli, APeerIsFoundByNameOrByFingerprint)
    {
        std::string error;
        EXPECT_EQ(FindPeer(Peers, "studio", error), &Peers[0]);
        EXPECT_EQ(FindPeer(Peers, "laptop", error), &Peers[1]);
        EXPECT_EQ(FindPeer(Peers, "STUDIO 2", error), &Peers[2]);
        EXPECT_EQ(FindPeer(Peers, "cd56", error), &Peers[2]);
        EXPECT_EQ(FindPeer(Peers, Peers[1].fingerprint, error), &Peers[1]);
    }

    TEST(GenCli, AnUnclearOrUnknownPeerIsNotGuessed)
    {
        std::string error;
        EXPECT_EQ(FindPeer(Peers, "ab", error), nullptr);
        EXPECT_NE(error.find("No paired computer"), std::string::npos);
        EXPECT_EQ(FindPeer(Peers, "ab12", error), &Peers[0]);
        const std::vector<ApiPeer> twins{Peers[0], {"other", "ab12" + std::string(60, '9'), true, "", 0}};
        EXPECT_EQ(FindPeer(twins, "ab12", error), nullptr);
        EXPECT_NE(error.find("More than one"), std::string::npos);
        EXPECT_EQ(FindPeer(Peers, "nas", error), nullptr);
        EXPECT_EQ(FindPeer({}, "studio", error), nullptr);
    }

    TEST(GenCli, PeersPrintAsJsonAndAsATable)
    {
        EXPECT_EQ(PeersJson({}), "[]\n");
        EXPECT_EQ(PeersJson({Peers[0], Peers[1]}), "[\n  " + EncodeApiPeer(Peers[0]) + ",\n  " + EncodeApiPeer(Peers[1]) + "\n]\n");
        const std::string table = PeersTable(Peers);
        EXPECT_NE(table.find("studio    " + Peers[0].fingerprint + "  online   192.168.1.20:40211\n"), std::string::npos) << table;
        EXPECT_NE(table.find("Laptop    " + Peers[1].fingerprint + "  offline  -\n"), std::string::npos) << table;
    }

    TEST(GenCli, TheLabelDefaultsToTheSpecsName)
    {
        EXPECT_EQ(DefaultGenLabel("/tmp/jobs/fire-wall-clip.json"), "fire-wall-clip");
        EXPECT_EQ(DefaultGenLabel("spec"), "spec");
        EXPECT_EQ(DefaultGenLabel(".json"), ".json");
    }
}
