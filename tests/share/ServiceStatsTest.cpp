#include "ServiceFixture.h"

namespace Gibson
{
    TEST(Service, StatsFlowOnlyToWatchers)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        PeerStats stats;
        stats.cpuPercent = 35;
        stats.cores = 8;
        stats.memUsed = 4e9;
        stats.memTotal = 16e9;
        stats.disks.push_back({"/", 50e9, 100e9});
        // Nobody watches yet: nothing is known about b.
        pair.b.service->SetLocalStats(stats);
        TestSupport::RunUntil([] { return false; }, 500);
        EXPECT_FALSE(pair.a.Other()->stats.known);

        pair.a.service->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->stats.known; });
        EXPECT_EQ(pair.a.Other()->stats.cpuPercent, 35);
        EXPECT_EQ(pair.a.Other()->stats.disks.size(), 1u);
        EXPECT_TRUE(pair.b.service->BeingWatched());

        stats.cpuPercent = 60;
        pair.b.service->SetLocalStats(stats);
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->stats.cpuPercent == 60; });

        pair.a.service->SetWatching(false);
        ASSERT_EVENTUALLY([&] { return !pair.b.service->BeingWatched(); });
    }

    TEST(Service, PortNamesReachWatchers)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        // Set before anyone watches: it comes with the subscription.
        pair.b.service->SetLocalPortNames({{48577, "hermes", "hermes"}});
        pair.a.service->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->portNames.size() == 1; });
        EXPECT_EQ(pair.a.Other()->portNames[0], (PeerPortName{48577, "hermes", "hermes"}));
        // And when it changes.
        pair.b.service->SetLocalPortNames({{41389, "", "claude"}, {48577, "hermes", "hermes"}});
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->portNames.size() == 2; });
        EXPECT_EQ(pair.a.Other()->portNames[0].process, "claude");
    }

    TEST(Service, TheWebPortReachesWatchersAndGoesWhenTurnedOff)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SetLocalWebPort(47616);
        pair.a.service->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->webPort == 47616; });
        // Turned off, it says so, and the other computer forgets it.
        pair.b.service->SetLocalWebPort(0);
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->webPort == 0; });
    }

    TEST(Service, TheCpuTemperatureReachesWatchersAndComesWithTheSubscription)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        // Told before anyone watches: it comes when they start.
        pair.b.service->SetLocalCpuTemp(70);
        pair.a.service->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->celsius == 70; });
        pair.b.service->SetLocalCpuTemp(55);
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->celsius == 55; });
    }

    TEST(Service, ThePrismModelReachesWatchersAndItsMeshIsServedAlone)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        const std::vector<uint8_t> mesh{'G', 'B', 'M', '1', 7, 7, 7};
        const std::string key = Sha256Hex(std::string_view(reinterpret_cast<const char*>(mesh.data()), mesh.size()));
        const std::string other(64, 'e');
        pair.b.service->SetPrismMeshReader([&](const std::string& asked) { return asked == key || asked == other ? mesh : std::vector<uint8_t>{}; });
        // Set before anyone watches: it comes with the subscription.
        pair.b.service->SetLocalPrismModel(key);
        pair.a.service->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->prismModel == key; });

        bool done = false;
        bool ok = false;
        std::vector<uint8_t> got;
        pair.a.service->FetchPrismMesh(pair.b.service->Fingerprint(), key, [&](bool success, std::vector<uint8_t> bytes, const std::string&) {
            ok = success;
            got = std::move(bytes);
            done = true;
        });
        ASSERT_EVENTUALLY([&] { return done; });
        EXPECT_TRUE(ok);
        EXPECT_EQ(got, mesh);

        // Only the one shown: any other key is refused, even one the reader would give.
        done = false;
        std::string error;
        pair.a.service->FetchPrismMesh(pair.b.service->Fingerprint(), other, [&](bool success, std::vector<uint8_t>, const std::string& why) {
            ok = success;
            error = why;
            done = true;
        });
        ASSERT_EVENTUALLY([&] { return done; });
        EXPECT_FALSE(ok);
        EXPECT_NE(error.find("not on its prism"), std::string::npos);

        // Back to plain: watchers forget it.
        pair.b.service->SetLocalPrismModel("");
        ASSERT_EVENTUALLY([&] { return pair.a.Other()->prismModel.empty(); });
    }

    TEST(Service, APrismIsSetOnlyWhereRemoteCommandsAreOn)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        const std::vector<uint8_t> mesh{'G', 'B', 'M', '1', 1, 2, 3};
        const std::string key = Sha256Hex(std::string_view(reinterpret_cast<const char*>(mesh.data()), mesh.size()));
        const auto set = [&](const std::string& withKey, std::vector<uint8_t> bytes) {
            bool done = false;
            std::pair<bool, std::string> result;
            pair.a.service->SetPeerPrism(pair.b.service->Fingerprint(), withKey, std::move(bytes), [&](bool ok, const std::string& error) {
                result = {ok, error};
                done = true;
            });
            EXPECT_EVENTUALLY([&] { return done; });
            return result;
        };

        pair.b.service->SetRemoteCommands(false);
        const auto refused = set(key, mesh);
        EXPECT_FALSE(refused.first);
        EXPECT_NE(refused.second.find("Remote commands are off"), std::string::npos);
        EXPECT_TRUE(pair.b.prismSets.empty());

        pair.b.service->SetRemoteCommands(true);
        EXPECT_TRUE(set(key, mesh).first);
        ASSERT_EVENTUALLY([&] { return pair.b.prismSets.size() == 1; });
        EXPECT_NE(pair.b.prismSets[0].find(":" + key + ":7"), std::string::npos);

        // Bytes that are not what the key names are refused there.
        std::vector<uint8_t> bent = mesh;
        bent.back() = 9;
        const auto broken = set(key, bent);
        EXPECT_FALSE(broken.first);
        EXPECT_NE(broken.second.find("did not arrive whole"), std::string::npos);

        // And back to plain.
        EXPECT_TRUE(set("", {}).first);
        ASSERT_EVENTUALLY([&] { return pair.b.prismSets.size() == 2; });
        EXPECT_NE(pair.b.prismSets[1].find("::0"), std::string::npos);
    }
}
