#include "LocalApi.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

namespace Gibson
{
    namespace
    {
        const std::string FingerprintA(64, 'a');
        const std::string FingerprintB(64, 'b');
    }

    TEST(LocalApi, APeerIsOneLineOfJson)
    {
        const ApiPeer peer{"studio", FingerprintA, true, "192.168.1.20", 22, "yuri"};
        EXPECT_EQ(EncodeApiPeer(peer), "{\"name\":\"studio\",\"fingerprint\":\"" + FingerprintA +
                                           "\",\"online\":true,\"address\":\"192.168.1.20\",\"port\":22,\"user\":\"yuri\"}");
        EXPECT_EQ(ParseApiPeer(EncodeApiPeer(peer)), peer);
    }

    TEST(LocalApi, AwkwardNamesAreEscapedAndComeBack)
    {
        const ApiPeer peer{"Yuri's \"big\" PC \\ ünï", FingerprintB, false, "", 0};
        const std::string line = EncodeApiPeer(peer);
        EXPECT_EQ(line.find('\n'), std::string::npos);
        EXPECT_EQ(ParseApiPeer(line), peer);
        // A name with control characters is cleaned before it is sent.
        const ApiPeer odd{"tab\there", FingerprintB, false, "", 0};
        EXPECT_EQ(ParseApiPeer(EncodeApiPeer(odd))->name, "tabhere");
        EXPECT_EQ(JsonString("a\tb"), "\"a\\u0009b\"");
    }

    TEST(LocalApi, OtherJsonSpellingsAreUnderstood)
    {
        const std::string line = " { \"port\" : 7, \"address\": \"10.0.0.2\", \"online\": false, \"fingerprint\": \"" + FingerprintA +
                                 "\", \"name\": \"caf\\u00e9 \\ud83d\\ude00\", \"extra\": 1.5 } ";
        const std::optional<ApiPeer> peer = ParseApiPeer(line);
        ASSERT_TRUE(peer);
        EXPECT_EQ(peer->name, "café 😀");
        EXPECT_EQ(peer->port, 7);
        EXPECT_FALSE(peer->online);
    }

    TEST(LocalApi, WhatIsNotAPeerIsRefused)
    {
        EXPECT_FALSE(ParseApiPeer(""));
        EXPECT_FALSE(ParseApiPeer("[]"));
        EXPECT_FALSE(ParseApiPeer("{\"name\":\"x\"}"));
        EXPECT_FALSE(ParseApiPeer("{\"name\":\"x\",\"fingerprint\":\"short\",\"online\":true,\"address\":\"\",\"port\":0}"));
        EXPECT_FALSE(ParseApiPeer("{\"name\":\"x\",\"fingerprint\":\"" + FingerprintA + "\",\"online\":true,\"address\":\"\",\"port\":70000}"));
        EXPECT_FALSE(ParseApiPeer("{\"name\":\"x\",\"fingerprint\":\"" + FingerprintA + "\",\"online\":\"yes\",\"address\":\"\",\"port\":1}"));
        EXPECT_FALSE(ParseApiPeer("{\"name\":\"x\",\"fingerprint\":\"" + FingerprintA + "\",\"online\":true,\"address\":\"\",\"port\":1} trailing"));
    }

    TEST(LocalApi, OnlyPairedOtherComputersAreListed)
    {
        std::vector<PeerView> views(4);
        views[0].self = true;
        views[0].paired = true;
        views[0].fingerprint = std::string(64, 'c');
        views[1] = PeerView{};
        views[1].fingerprint = FingerprintA;
        views[1].name = "studio";
        views[1].paired = true;
        views[1].state = PeerState::Online;
        views[1].address = "192.168.1.20";
        views[1].port = 40211;
        views[2].fingerprint = FingerprintB;
        views[2].name = "laptop";
        views[2].paired = true;
        views[2].state = PeerState::Asleep;
        views[2].port = 1234;
        views[3].fingerprint = std::string(64, 'd');
        views[3].name = "stranger";
        const std::vector<ApiPeer> peers = ApiPeersOf(views);
        ASSERT_EQ(peers.size(), 2u);
        EXPECT_EQ(peers[0], (ApiPeer{"studio", FingerprintA, true, "192.168.1.20", 40211}));
        // Never heard from: no address, so no port either.
        EXPECT_EQ(peers[1], (ApiPeer{"laptop", FingerprintB, false, "", 0}));
    }

    TEST(LocalApi, PeersIsAnsweredWithALinePerPeerAndAnEmptyLine)
    {
        const std::vector<ApiPeer> peers{{"a", FingerprintA, true, "10.0.0.1", 1}, {"b", FingerprintB, false, "", 0}};
        EXPECT_EQ(AnswerApi("PEERS", peers), EncodeApiPeer(peers[0]) + "\n" + EncodeApiPeer(peers[1]) + "\n\n");
        EXPECT_EQ(AnswerApi("PEERS", {}), "\n");
        EXPECT_FALSE(AnswerApi("peers", peers));
        EXPECT_FALSE(AnswerApi("EXEC rm -rf", peers));
    }

    TEST(LocalApi, TheSocketIsPrivateAndAnswersPeers)
    {
        TestSupport::TempDir dir;
        const std::string path = dir / "run/gibson/api.sock";
        const std::vector<ApiPeer> listed{{"studio", FingerprintA, true, "127.0.0.1", 4242}};
        LocalApi api;
        ASSERT_TRUE(api.Start(path, [&] { return std::optional{listed}; }));
        struct stat info{};
        ASSERT_EQ(stat(path.c_str(), &info), 0);
        EXPECT_TRUE(S_ISSOCK(info.st_mode));
        EXPECT_EQ(info.st_mode & 0777, 0600u);

        std::vector<ApiPeer> peers;
        std::string error;
        ASSERT_TRUE(AskPeers(path, peers, error)) << error;
        EXPECT_EQ(peers, listed);

        // Anything else is not answered.
        const int fd = ConnectLocal(path);
        ASSERT_GE(fd, 0);
        ASSERT_TRUE(SendAllFd(fd, "HELLO\n"));
        char byte = 0;
        EXPECT_EQ(read(fd, &byte, 1), 0);
        close(fd);

        api.Stop();
        EXPECT_FALSE(g_file_test(path.c_str(), G_FILE_TEST_EXISTS));
        EXPECT_FALSE(AskPeers(path, peers, error));
        EXPECT_NE(error.find("not running"), std::string::npos);
    }

    TEST(LocalApi, NoAnswerIsNotAnEmptyList)
    {
        TestSupport::TempDir dir;
        const std::string path = dir / "api.sock";
        LocalApi api;
        ASSERT_TRUE(api.Start(path, [] { return std::optional<std::vector<ApiPeer>>{}; }));
        std::vector<ApiPeer> peers;
        std::string error;
        EXPECT_FALSE(AskPeers(path, peers, error));
        EXPECT_NE(error.find("did not answer"), std::string::npos);
    }
}
