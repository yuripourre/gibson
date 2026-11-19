#include "Listener.h"

#include "MainLoop.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <atomic>
#include <thread>

namespace Gibson
{
    namespace
    {
        struct Machine
        {
            TestSupport::TempDir folder;
            Identity identity;
            Machine() { EXPECT_TRUE(identity.LoadOrCreate(folder / "identity")); }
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

    TEST(Tls, PinsBothEndsAndEchoesAFrame)
    {
        Machine server, client;
        std::string seenFingerprint;
        Listener listener;
        const uint16_t port = listener.Start(server.identity, [&](Channel& channel, const std::string&) {
            seenFingerprint = channel.PeerFingerprint();
            Fields request;
            if (channel.ReadFrame(request))
            {
                channel.WriteFrame({"OK", request.size() > 1 ? request[1] : ""});
            }
        });
        ASSERT_NE(port, 0);

        std::atomic<bool> done{false};
        Fields reply;
        std::string error;
        std::thread worker([&] {
            std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", port, client.identity, server.identity.Fingerprint(), error));
            if (channel)
            {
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
        listener.Stop();
    }

    TEST(Tls, ListensOnThePreferredPortWhileItIsFree)
    {
        Machine server;
        Listener first, second;
        const uint16_t port = first.Start(server.identity, [](Channel&, const std::string&) {});
        ASSERT_NE(port, 0);
        // Taken: any other port.
        const uint16_t other = second.Start(server.identity, [](Channel&, const std::string&) {}, port);
        EXPECT_NE(other, 0);
        EXPECT_NE(other, port);
        // Free again: that one.
        first.Stop();
        EXPECT_EQ(second.Start(server.identity, [](Channel&, const std::string&) {}, port), port);
        second.Stop();
    }

    TEST(Tls, RefusesAnImpostor)
    {
        Machine server, client, stranger;
        Listener listener;
        const uint16_t port = listener.Start(server.identity, [](Channel&, const std::string&) {});
        ASSERT_NE(port, 0);
        std::atomic<bool> done{false};
        bool connected = true;
        std::string error;
        std::thread worker([&] {
            // Expecting someone else's fingerprint: the server's certificate is not it.
            std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", port, client.identity, stranger.identity.Fingerprint(), error));
            connected = channel != nullptr;
            done = true;
        });
        EXPECT_TRUE(TestSupport::RunUntil([&] { return done.load(); }, 10000));
        worker.join();
        EXPECT_FALSE(connected);
        listener.Stop();
    }
}
