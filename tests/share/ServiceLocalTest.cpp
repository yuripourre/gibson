#include "ServiceFixture.h"

namespace Gibson
{
    TEST(Service, PairedComputersAreListedOnTheLocalSocket)
    {
        PairedPair pair({}, [](ShareSettings& settings, TestSupport::TempDir& home) { settings.apiSocket = home / "run/api.sock"; });
        ASSERT_TRUE(pair.Pair());
        const std::string path = pair.a.home / "run/api.sock";
        std::vector<ApiPeer> peers;
        std::string error;
        std::atomic<bool> asked{false};
        std::thread client([&] {
            AskPeers(path, peers, error);
            asked = true;
        });
        TestSupport::RunUntil([&] { return asked.load(); }, WaitMs);
        client.join();
        ASSERT_EQ(peers.size(), 1u) << error;
        EXPECT_EQ(peers[0].fingerprint, pair.b.service->Fingerprint());
        EXPECT_TRUE(peers[0].online);
        EXPECT_FALSE(peers[0].address.empty());
        EXPECT_EQ(peers[0].port, pair.b.settings.sshPort);
        pair.b.service.reset();
        pair.a.service.reset();
        EXPECT_FALSE(g_file_test(path.c_str(), G_FILE_TEST_EXISTS));
    }

    namespace
    {
        // A UDP port nobody uses, so a machine on it hears no one else's beacons.
        uint16_t LonelyBeaconPort()
        {
            g_autoptr(GSocket) probe = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_DEFAULT, nullptr);
            g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
            g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, 0);
            if (probe == nullptr || !g_socket_bind(probe, address, FALSE, nullptr))
            {
                return 0;
            }
            g_autoptr(GSocketAddress) bound = g_socket_get_local_address(probe, nullptr);
            return bound ? g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(bound)) : 0;
        }
    }

    TEST(Service, AComputerAddedByAddressGetsADoorPairsAndLinks)
    {
        // Two machines that cannot hear each other's beacons, as across the internet.
        Machine server{true, UpdatePolicy::Ask, [](ShareSettings& settings, TestSupport::TempDir&) { settings.beaconPort = LonelyBeaconPort(); }};
        ASSERT_TRUE(server.service->Start());
        const std::string entry = "127.0.0.1:" + std::to_string(server.settings.sshPort);
        Machine desk{true, UpdatePolicy::Ask, [&](ShareSettings& settings, TestSupport::TempDir&) {
            settings.beaconPort = LonelyBeaconPort();
            settings.hosts = [entry] { return std::vector<std::string>{entry}; };
        }};
        ASSERT_TRUE(desk.service->Start());

        ASSERT_EVENTUALLY([&] { return desk.Other() != nullptr; });
        EXPECT_EQ(desk.Other()->fingerprint, server.service->Fingerprint());
        EXPECT_EQ(desk.Other()->host, entry);
        EXPECT_EQ(desk.Other()->state, PeerState::Unpaired);
        // The server heard nothing of the desk: no beacon reached it.
        EXPECT_EQ(server.Other(), nullptr);

        bool finished = false, accepted = false;
        desk.service->Pair(server.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
        ASSERT_TRUE(accepted);
        EXPECT_EVENTUALLY([&] { return Sees(desk, PeerState::Online) && Sees(server, PeerState::Online); });

        // Paired, it browses like any other.
        bool listed = false, ok = false;
        desk.service->List(server.service->Fingerprint(), "", [&](RemoteListing listing) {
            listed = true;
            ok = listing.ok;
        });
        ASSERT_EVENTUALLY([&] { return listed; });
        EXPECT_TRUE(ok);
    }

    TEST(Service, AnAddressThatAnswersNothingMakesNoDoor)
    {
        Machine desk{true, UpdatePolicy::Ask, [](ShareSettings& settings, TestSupport::TempDir&) {
            settings.beaconPort = LonelyBeaconPort();
            settings.hosts = [] { return std::vector<std::string>{"127.0.0.1:1", "not a host!"}; };
        }};
        ASSERT_TRUE(desk.service->Start());
        TestSupport::RunUntil([] { return false; }, 1500);
        EXPECT_EQ(desk.Other(), nullptr);
    }
}
