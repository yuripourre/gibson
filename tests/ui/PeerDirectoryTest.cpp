#include "sharing/PeerDirectory.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        PeerView Peer(const std::string& fingerprint, const std::string& name)
        {
            PeerView peer;
            peer.fingerprint = fingerprint;
            peer.name = name;
            return peer;
        }
    }

    TEST(PeerDirectory, FindsAComputerByItsFingerprint)
    {
        PeerDirectory directory;
        directory.Set({Peer("aaaa", "Laptop"), Peer("bbbb", "Desktop")});
        ASSERT_NE(directory.Find("bbbb"), nullptr);
        EXPECT_EQ(directory.Find("bbbb")->name, "Desktop");
        EXPECT_EQ(directory.Find("cccc"), nullptr);
        EXPECT_EQ(directory.All().size(), 2u);
    }

    TEST(PeerDirectory, NamesTheComputerOrAShortFingerprint)
    {
        PeerDirectory directory;
        directory.Set({Peer("aaaaaaaaaaaaaaaaaaaaaaaa", "Laptop")});
        EXPECT_EQ(directory.NameOf("aaaaaaaaaaaaaaaaaaaaaaaa"), "Laptop");
        EXPECT_EQ(directory.NameOf("bbbbbbbbbbbbbbbbbbbbbbbb"), ShortFingerprint("bbbbbbbbbbbbbbbbbbbbbbbb"));
    }
}
