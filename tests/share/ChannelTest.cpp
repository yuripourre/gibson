#include "Listener.h"

#include "FakeSsh.h"
#include "MainLoop.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

namespace Gibson
{
    namespace
    {
        // A machine: an id, a port ssh would listen on (never opened) and the socket its Gibson listens on.
        struct Machine
        {
            TestSupport::TempDir folder;
            Identity identity;
            uint16_t port{TestSupport::NextSshPort()};
            Machine()
            {
                TestSupport::InstallFakeSsh();
                EXPECT_TRUE(identity.LoadOrCreate(folder / "identity"));
            }
            std::string Socket() const { return TestSupport::SocketFor(port); }
        };
    }

    TEST(Identity, KeepsItsFingerprintAcrossRuns)
    {
        TestSupport::TempDir folder;
        Identity first, second;
        ASSERT_TRUE(first.LoadOrCreate(folder / "id"));
        ASSERT_TRUE(second.LoadOrCreate(folder / "id"));
        EXPECT_EQ(first.Fingerprint(), second.Fingerprint());
        EXPECT_TRUE(ValidFingerprint(first.Fingerprint()));
    }

    TEST(Identity, DiffersFromOneMachineToTheNext)
    {
        TestSupport::TempDir folder;
        Identity first, second;
        ASSERT_TRUE(first.LoadOrCreate(folder / "one"));
        ASSERT_TRUE(second.LoadOrCreate(folder / "two"));
        EXPECT_NE(first.Fingerprint(), second.Fingerprint());
    }

    TEST(Identity, KeepsTheIdAnOlderCertificateGave)
    {
        // A computer from before ssh: its certificate's SHA-256 is still what the others know it by.
        TestSupport::TempDir folder;
        const std::string der = "not a real certificate, only bytes";
        g_autofree char* body = g_base64_encode(reinterpret_cast<const guchar*>(der.data()), der.size());
        const std::string pem = std::string("-----BEGIN CERTIFICATE-----\n") + body + "\n-----END CERTIFICATE-----\n";
        folder.MakeFolder("identity");
        ASSERT_TRUE(g_file_set_contents((folder / "identity/cert.pem").c_str(), pem.c_str(), static_cast<gssize>(pem.size()), nullptr));
        Identity identity;
        ASSERT_TRUE(identity.LoadOrCreate(folder / "identity"));
        EXPECT_EQ(identity.Fingerprint(), Sha256Hex(der));
        Identity again;
        ASSERT_TRUE(again.Load(folder / "identity"));
        EXPECT_EQ(again.Fingerprint(), identity.Fingerprint());
    }

    TEST(Identity, LoadDoesNotMakeOne)
    {
        TestSupport::TempDir folder;
        Identity identity;
        EXPECT_FALSE(identity.Load(folder / "none"));
    }

    TEST(Channel, TwoMachinesTalkThroughSshAndKnowEachOther)
    {
        Machine server, client;
        std::string seenFingerprint, seenAddress;
        Listener listener;
        ASSERT_TRUE(listener.Start(server.identity, [&](Channel& channel, const std::string& address) {
            seenFingerprint = channel.PeerFingerprint();
            seenAddress = address;
            Fields request;
            if (channel.ReadFrame(request))
            {
                channel.WriteFrame({"OK", request.size() > 1 ? request[1] : ""});
            }
        }, server.Socket()));

        std::atomic<bool> done{false};
        Fields reply;
        std::string error, serverSeen;
        std::thread worker([&] {
            std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", server.port, "", client.identity, server.identity.Fingerprint(), error));
            if (channel)
            {
                serverSeen = channel->PeerFingerprint();
                channel->WriteFrame({"ECHO", "hello"});
                channel->ReadFrame(reply);
            }
            done = true;
        });
        EXPECT_TRUE(TestSupport::RunUntil([&] { return done.load(); }, 10000));
        worker.join();
        ASSERT_EQ(reply.size(), 2u) << error;
        EXPECT_EQ(reply[1], "hello");
        EXPECT_EQ(seenFingerprint, client.identity.Fingerprint());
        EXPECT_EQ(serverSeen, server.identity.Fingerprint());
        // Where the login came from, as sshd says it (SSH_CONNECTION).
        EXPECT_EQ(seenAddress, "127.0.0.1");
        listener.Stop();
    }

    TEST(Channel, TheSocketIsOnlyThisUsers)
    {
        Machine server;
        Listener listener;
        ASSERT_TRUE(listener.Start(server.identity, [](Channel&, const std::string&) {}, server.Socket()));
        struct stat info{};
        ASSERT_EQ(stat(server.Socket().c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
        listener.Stop();
        EXPECT_NE(stat(server.Socket().c_str(), &info), 0);
    }

    TEST(Channel, RefusesAnotherComputerThanTheOneExpected)
    {
        Machine server, client, other;
        Listener listener;
        ASSERT_TRUE(listener.Start(server.identity, [](Channel&, const std::string&) {}, server.Socket()));
        std::atomic<bool> done{false};
        bool connected = true;
        std::string error;
        std::thread worker([&] {
            // Expecting someone else's id: this is not it (the address now answers as another computer).
            std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", server.port, "", client.identity, other.identity.Fingerprint(), error));
            connected = channel != nullptr;
            done = true;
        });
        EXPECT_TRUE(TestSupport::RunUntil([&] { return done.load(); }, 10000));
        worker.join();
        EXPECT_FALSE(connected);
        EXPECT_NE(error.find("different computer"), std::string::npos) << error;
        listener.Stop();
    }

    TEST(Channel, SaysWhySshCouldNotGetIn)
    {
        // Nobody listens on that port's socket: the bridge says Gibson is not running there.
        Machine client;
        std::string error;
        std::atomic<bool> done{false};
        bool connected = true;
        std::thread worker([&] {
            std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", TestSupport::NextSshPort(), "", client.identity, {}, error));
            connected = channel != nullptr;
            done = true;
        });
        EXPECT_TRUE(TestSupport::RunUntil([&] { return done.load(); }, 10000));
        worker.join();
        EXPECT_FALSE(connected);
        EXPECT_FALSE(error.empty());
    }

    TEST(Channel, SshIsRunAsTheUserSaysWithKeysOnly)
    {
        const SshPeer target{"203.0.113.7", 2222, "gibson"};
        const std::vector<std::string> argv = SshArguments(target);
        EXPECT_EQ(argv.front().empty(), false);
        const auto has = [&](const std::string& word) { return std::find(argv.begin(), argv.end(), word) != argv.end(); };
        EXPECT_TRUE(has("BatchMode=yes"));
        EXPECT_TRUE(has("2222"));
        EXPECT_TRUE(has("gibson"));
        EXPECT_TRUE(has("203.0.113.7"));
        // Nothing the other computer says can be read by ssh as an option.
        const auto dashes = std::find(argv.begin(), argv.end(), "--");
        ASSERT_NE(dashes, argv.end());
        EXPECT_EQ(*(dashes + 1), "203.0.113.7");
        EXPECT_NE(argv.back().find("gibson-attach"), std::string::npos);
    }

    TEST(Channel, SshsOwnWordsAreMadeIntoSomethingToActOn)
    {
        const SshPeer target{"203.0.113.7", 22, "gibson"};
        EXPECT_NE(DescribeSshFailure("Host key verification failed.", target).find("ssh gibson@203.0.113.7"), std::string::npos);
        EXPECT_NE(DescribeSshFailure("gibson@203.0.113.7: Permission denied (publickey).", target).find("ssh-copy-id"), std::string::npos);
        EXPECT_EQ(DescribeSshFailure("", target), "Could not connect to gibson@203.0.113.7 over ssh.");
    }

    TEST(Channel, ASilentPeerIsCutOffByTheTimeout)
    {
        Machine machine;
        int ends[2];
        ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, ends), 0);
        // The other end says who it is, then nothing more.
        const std::string hello = EncodeFrame({"VIA", "203.0.113.9"}) + EncodeFrame({"ID", std::string(64, 'a')});
        ASSERT_EQ(write(ends[1], hello.data(), hello.size()), static_cast<ssize_t>(hello.size()));
        std::unique_ptr<Channel> channel(Channel::Accept(MakeLocalTransport(ends[0]), machine.identity));
        ASSERT_NE(channel, nullptr);
        EXPECT_EQ(channel->PeerFingerprint(), std::string(64, 'a'));
        EXPECT_EQ(channel->PeerAddress(), "203.0.113.9");
        channel->SetTimeout(1);
        Fields frame;
        const gint64 start = g_get_monotonic_time();
        EXPECT_FALSE(channel->ReadFrame(frame));
        // Cut off by the watchdog, not left to wait for ever.
        EXPECT_LT(g_get_monotonic_time() - start, 10 * G_USEC_PER_SEC);
        close(ends[1]);
    }

    TEST(Channel, ATricklingPeerCannotHoldTheFirstFrameOpenPastItsDeadline)
    {
        Machine machine;
        int ends[2];
        ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, ends), 0);
        const std::string hello = EncodeFrame({"VIA", "203.0.113.9"}) + EncodeFrame({"ID", std::string(64, 'b')});
        ASSERT_EQ(write(ends[1], hello.data(), hello.size()), static_cast<ssize_t>(hello.size()));
        std::unique_ptr<Channel> channel(Channel::Accept(MakeLocalTransport(ends[0]), machine.identity));
        ASSERT_NE(channel, nullptr);
        const gint64 start = g_get_monotonic_time();
        channel->SetReadDeadline(start + 1 * G_USEC_PER_SEC);
        // A frame that says it is long, then a byte at a time: it keeps the connection busy, never finishes.
        std::atomic<bool> stop{false};
        std::thread trickle([&] {
            const char length[4] = {0, 0, 0, 100};
            (void) !write(ends[1], length, sizeof(length));
            while (!stop)
            {
                if (write(ends[1], "x", 1) <= 0)
                {
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
        });
        Fields frame;
        EXPECT_FALSE(channel->ReadFrame(frame));
        EXPECT_LT(g_get_monotonic_time() - start, 6 * G_USEC_PER_SEC);
        stop = true;
        close(ends[1]);
        trickle.join();
    }
}
