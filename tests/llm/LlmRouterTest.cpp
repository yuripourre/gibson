#include "LlmModels.h"
#include "LlmRouter.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        PeerView Node(const std::string& name, std::vector<std::string> models, bool self = false, PeerState state = PeerState::Online, bool paired = true)
        {
            PeerView view;
            view.fingerprint = "fp-" + name;
            view.name = name;
            view.self = self;
            view.paired = paired;
            view.state = state;
            view.llmModels = std::move(models);
            return view;
        }

        std::vector<std::string> Names(const std::vector<PeerView>& nodes)
        {
            std::vector<std::string> names;
            for (const PeerView& node : nodes)
            {
                names.push_back(node.name);
            }
            return names;
        }
    }

    TEST(LlmRouter, TheDefaultTagMatchesTheBareName)
    {
        EXPECT_TRUE(LlmModelMatches("llama3.2:latest", "llama3.2"));
        EXPECT_TRUE(LlmModelMatches("llama3.2", "llama3.2:latest"));
        EXPECT_TRUE(LlmModelMatches("qwen2.5:7b", "qwen2.5:7b"));
        EXPECT_FALSE(LlmModelMatches("qwen2.5:7b", "qwen2.5"));
        EXPECT_FALSE(LlmModelMatches("a", ""));
    }

    TEST(LlmRouter, OnlyReachableComputersServingTheModelAreNodes)
    {
        const std::vector<PeerView> peers = {Node("me", {"m"}, true), Node("up", {"m"}), Node("asleep", {"m"}, false, PeerState::Asleep),
            Node("stranger", {"m"}, false, PeerState::Online, false), Node("other", {"x"})};
        EXPECT_EQ(Names(LlmNodesFor(peers, "m", "")), (std::vector<std::string>{"me", "up"}));
        EXPECT_EQ(Names(LlmNodesFor(peers, "m", "UP")), (std::vector<std::string>{"up"}));
        EXPECT_EQ(Names(LlmNodesFor(peers, "m", "fp-u")), (std::vector<std::string>{"up"}));
        EXPECT_TRUE(LlmNodesFor(peers, "m", "nobody").empty());
        EXPECT_TRUE(LlmNodesFor(peers, "missing", "").empty());
    }

    TEST(LlmRouter, TheLeastBusyGoesFirstAndFullOrTriedOnesAreLeftOut)
    {
        const std::vector<PeerView> peers = {Node("a", {"m"}), Node("b", {"m"}), Node("c", {"m"})};
        std::map<std::string, int> load{{"fp-a", 2}, {"fp-b", 1}, {"fp-c", 4}};
        EXPECT_EQ(Names(LlmCandidates(peers, "m", "", load, 4, {}, 0)), (std::vector<std::string>{"b", "a"}));
        EXPECT_EQ(Names(LlmCandidates(peers, "m", "", load, 4, {"fp-b"}, 0)), (std::vector<std::string>{"a"}));
        EXPECT_TRUE(LlmCandidates(peers, "m", "", {{"fp-a", 4}, {"fp-b", 4}, {"fp-c", 4}}, 4, {}, 0).empty());
    }

    TEST(LlmRouter, TiesAreSpreadByRotationAndThisComputerWinsOnlyWhenTied)
    {
        const std::vector<PeerView> peers = {Node("a", {"m"}), Node("b", {"m"}), Node("c", {"m"})};
        EXPECT_EQ(LlmCandidates(peers, "m", "", {}, 4, {}, 0).front().name, "a");
        EXPECT_EQ(LlmCandidates(peers, "m", "", {}, 4, {}, 1).front().name, "b");
        EXPECT_EQ(LlmCandidates(peers, "m", "", {}, 4, {}, 5).front().name, "c");
        const std::vector<PeerView> withSelf = {Node("a", {"m"}), Node("me", {"m"}, true)};
        EXPECT_EQ(LlmCandidates(withSelf, "m", "", {}, 4, {}, 0).front().name, "me");
        EXPECT_EQ(LlmCandidates(withSelf, "m", "", {{"fp-me", 1}}, 4, {}, 0).front().name, "a");
    }

    TEST(LlmModels, TheListIsMergedSortedAndNamesWhoServes)
    {
        const std::vector<PeerView> peers = {Node("me", {"b", "a"}, true), Node("lab", {"a"}), Node("asleep", {"z"}, false, PeerState::Asleep)};
        EXPECT_EQ(LlmModelListJson(peers),
            R"({"object":"list","data":[{"id":"a","object":"model","created":0,"owned_by":"lab, me"},)"
            R"({"id":"b","object":"model","created":0,"owned_by":"me"}]})");
        EXPECT_EQ(LlmModelListJson({}), R"({"object":"list","data":[]})");
    }

    TEST(LlmModels, NamesAreQuoted)
    {
        const std::vector<PeerView> peers = {Node("Yuri's \"big\" PC", {"m"})};
        EXPECT_NE(LlmModelListJson(peers).find(R"("owned_by":"Yuri's \"big\" PC")"), std::string::npos);
    }
}
