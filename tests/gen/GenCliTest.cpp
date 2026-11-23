#include "GenCli.h"

#include "GenSlots.h"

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

    TEST(GenCli, ReadsTheDetachedJobCommands)
    {
        const auto start = Parse({"start", "--peer", "studio", "--spec", "s.json", "--input", "a.png", "--label", "night"});
        ASSERT_TRUE(start);
        EXPECT_EQ(start->verb, GenCommandLine::Verb::Start);
        EXPECT_EQ(start->spec, "s.json");
        EXPECT_EQ(start->inputs, std::vector<std::string>{"a.png"});
        EXPECT_EQ(start->label, "night");
        EXPECT_EQ(ErrorOf({"start", "--peer", "studio"}), "start needs --spec");
        EXPECT_EQ(ErrorOf({"start", "--peer", "studio", "--spec", "s.json", "--out", "o"}), "unexpected --out");

        const auto jobs = Parse({"jobs", "--peer", "studio", "--json"});
        ASSERT_TRUE(jobs);
        EXPECT_EQ(jobs->verb, GenCommandLine::Verb::Jobs);
        EXPECT_TRUE(jobs->json);

        const auto attach = Parse({"attach", "--peer", "studio", "k3x9a0b2c4d1", "--from", "40"});
        ASSERT_TRUE(attach);
        EXPECT_EQ(attach->verb, GenCommandLine::Verb::Attach);
        EXPECT_EQ(attach->id, "k3x9a0b2c4d1");
        EXPECT_EQ(attach->from, 40u);
        EXPECT_EQ(Parse({"attach", "k3x9a0b2c4d1", "--peer", "studio"})->from, 0u);
        EXPECT_EQ(ErrorOf({"attach", "--peer", "studio", "k3x9a0b2c4d1", "--from", "x"}), "--from needs a line number");

        const auto fetch = Parse({"fetch", "--peer", "studio", "k3x9a0b2c4d1", "--out", "o"});
        ASSERT_TRUE(fetch);
        EXPECT_EQ(fetch->verb, GenCommandLine::Verb::Fetch);
        EXPECT_EQ(fetch->out, "o");
        EXPECT_FALSE(fetch->keep);
        EXPECT_TRUE(Parse({"fetch", "--peer", "studio", "k3x9a0b2c4d1", "--out", "o", "--keep"})->keep);
        EXPECT_EQ(ErrorOf({"fetch", "--peer", "studio", "k3x9a0b2c4d1"}), "fetch needs --out");

        EXPECT_EQ(Parse({"cancel", "--peer", "studio", "k3x9a0b2c4d1"})->verb, GenCommandLine::Verb::Cancel);
        EXPECT_EQ(Parse({"remove", "--peer", "studio", "k3x9a0b2c4d1"})->verb, GenCommandLine::Verb::Remove);
        EXPECT_EQ(ErrorOf({"cancel", "--peer", "studio"}), "cancel needs a job id (gibson-gen jobs lists them)");
        EXPECT_EQ(ErrorOf({"cancel", "--peer", "studio", "../x"}), "../x is not a job id (gibson-gen jobs lists them)");
        EXPECT_EQ(ErrorOf({"cancel", "--peer", "studio", "k3x9a0b2c4d1", "k3x9a0b2c4d2"}), "unexpected k3x9a0b2c4d2");
        EXPECT_EQ(ErrorOf({"remove", "--peer", "studio", "k3x9a0b2c4d1", "--keep"}), "unexpected --keep");
        // Only the commands about one job take an id.
        EXPECT_EQ(ErrorOf({"jobs", "--peer", "studio", "k3x9a0b2c4d1"}), "unexpected k3x9a0b2c4d1");
        EXPECT_NE(GenUsage().find("gibson-gen attach --peer <name> <id> [--from N]"), std::string::npos);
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

    TEST(GenCli, APeerIsFoundByTheUserPartOfItsName)
    {
        const std::vector<ApiPeer> peers{
            {"Yuri on fedora", "ab12" + std::string(60, '0'), true, "192.168.1.20", 40211},
            {"Conan on fedora", "ab34" + std::string(60, '1'), false, "", 0},
            {"conan on fedora 2", "cd56" + std::string(60, '2'), true, "", 0},
        };
        std::string error;
        EXPECT_EQ(FindPeer(peers, "Yuri on fedora", error), &peers[0]);
        EXPECT_EQ(FindPeer(peers, "yuri", error), &peers[0]);
        // Two computers of the same user: not guessed, the full name still works.
        EXPECT_EQ(FindPeer(peers, "conan", error), nullptr);
        EXPECT_NE(error.find("More than one"), std::string::npos);
        EXPECT_EQ(FindPeer(peers, "Conan on fedora", error), &peers[1]);
        // The host alone is not a name.
        EXPECT_EQ(FindPeer(peers, "fedora", error), nullptr);
        EXPECT_NE(error.find("No paired computer"), std::string::npos);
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

    TEST(GenCli, ReadsWhatAJobNeeds)
    {
        const auto start = Parse({"start", "--peer", "studio", "--spec", "s.json", "--needs", "gpu", "--needs", "CPU,gpu"});
        ASSERT_TRUE(start);
        EXPECT_EQ(start->needs, (std::vector<std::string>{"cpu", "gpu"}));
        const auto run = Parse({"run", "--peer", "studio", "--spec", "s.json", "--out", "o", "--needs", "gpu"});
        ASSERT_TRUE(run);
        EXPECT_EQ(run->needs, std::vector<std::string>{"gpu"});
        // Naming nothing: what its spec says, else cpu, there.
        EXPECT_TRUE(Parse({"start", "--peer", "studio", "--spec", "s.json"})->needs.empty());
        EXPECT_NE(ErrorOf({"start", "--peer", "studio", "--spec", "s.json", "--needs", "../gpu"}).find("resource names"), std::string::npos);
        EXPECT_EQ(ErrorOf({"start", "--peer", "studio", "--spec", "s.json", "--needs"}), "--needs needs a value");
        EXPECT_EQ(ErrorOf({"jobs", "--peer", "studio", "--needs", "gpu"}), "unexpected --needs");
        EXPECT_NE(GenUsage().find("[--needs resource]..."), std::string::npos);
    }

    namespace
    {
        // What a computer's GENSTATUS says about its room, as Gibson writes it.
        std::string StatusWith(const GenLimits& limits, const std::vector<GenSlotMap>& running, const std::vector<std::vector<std::string>>& line = {})
        {
            return "{\"running\":false,\"slots\":" + GenSlotsJson(limits, running, line) + "}";
        }

        GenCandidate Candidate(const std::string& name, const GenLimits& limits, const std::vector<GenSlotMap>& running,
            const std::vector<std::vector<std::string>>& line = {})
        {
            const auto room = ParseGenRoom(StatusWith(limits, running, line));
            EXPECT_TRUE(room);
            return {ApiPeer{name, std::string(64, name[0]), true, "10.0.0.1", 41795}, room.value_or(GenRoom{})};
        }
    }

    TEST(GenCli, ReadsTheRoomInAStatus)
    {
        const auto room = ParseGenRoom(StatusWith({3, {{"gpu", 1}, {"cpu", 2}}}, {{{"gpu", 0}}}, {{"gpu"}}));
        ASSERT_TRUE(room);
        EXPECT_EQ(room->jobsFree, 2);
        EXPECT_EQ(room->running, 1);
        EXPECT_EQ(room->queued, 1);
        EXPECT_EQ(room->resources.at("gpu").limit, 1);
        EXPECT_EQ(room->resources.at("gpu").free, 0);
        EXPECT_EQ(room->resources.at("cpu").free, 2);
        EXPECT_EQ(room->defaultResource, "cpu");
        // An older Gibson's status has no slots.
        EXPECT_FALSE(ParseGenRoom("{\"running\":false}"));
        EXPECT_FALSE(ParseGenRoom("not json"));
    }

    TEST(GenCli, AutoSendsAJobWhereItStartsNow)
    {
        const std::vector<GenCandidate> computers{
            Candidate("busy", {1, {}}, {{{"cpu", 0}}}),
            Candidate("idle", {1, {}}, {}),
        };
        EXPECT_EQ(PickPeer(computers, {}), 1);
    }

    TEST(GenCli, AutoPrefersTheMostRoomLeft)
    {
        const std::vector<GenCandidate> computers{
            Candidate("small", {2, {}}, {{{"cpu", 0}}}),
            Candidate("large", {4, {}}, {{{"cpu", 0}}}),
        };
        EXPECT_EQ(PickPeer(computers, {"cpu"}), 1);
    }

    TEST(GenCli, AutoSendsAGpuJobWhereAGpuIsFree)
    {
        const std::vector<GenCandidate> computers{
            Candidate("cpu-only", {4, {{"gpu", 0}}}, {}),
            Candidate("gpu-busy", {3, {{"gpu", 1}}}, {{{"gpu", 0}}}),
            Candidate("gpu-free", {2, {{"gpu", 1}}}, {}),
        };
        EXPECT_EQ(PickPeer(computers, {"gpu"}), 2);
        // A computer that allows no GPU never takes a GPU job, even with room.
        EXPECT_EQ(PickPeer({computers[0]}, {"gpu"}), -1);
    }

    TEST(GenCli, AutoQueuesWhereTheLineIsShortestWhenAllAreBusy)
    {
        const std::vector<GenCandidate> computers{
            Candidate("long", {1, {}}, {{{"cpu", 0}}}, {{"cpu"}, {"cpu"}}),
            Candidate("short", {1, {}}, {{{"cpu", 0}}}, {{"cpu"}}),
        };
        EXPECT_EQ(PickPeer(computers, {}), 1);
        EXPECT_EQ(PickPeer({}, {}), -1);
    }

    TEST(GenCli, ASpecSaysWhatItNeeds)
    {
        EXPECT_EQ(SpecNeeds("{\"worker\":\"run\",\"needs\":\"gpu\"}"), (std::vector<std::string>{"gpu"}));
        EXPECT_EQ(SpecNeeds("{\"needs\":[\"gpu\",\"cpu\",\"gpu\"],\"run\":{\"script\":\"x\"}}"), (std::vector<std::string>{"cpu", "gpu"}));
        EXPECT_TRUE(SpecNeeds("{\"worker\":\"run\"}").empty());
        EXPECT_TRUE(SpecNeeds("").empty());
    }
}
