// peers.ini is read at every start. A damaged one must never stop Gibson, and must not
// let a malformed entry become a paired computer.

#include "PeerBook.h"

#include "TempDir.h"
#include "Wire.h"

#include <gtest/gtest.h>

#include <glib/gstdio.h>

namespace Gibson
{
    namespace
    {
        const std::string Id(FingerprintChars, 'c');

        PeerBook Loaded(const std::string& text)
        {
            PeerBook book("/nonexistent/peers.ini");
            book.Parse(text);
            return book;
        }
    }

    TEST(PeerBookCorruption, EmptyAndGarbageFilesGiveAnEmptyBook)
    {
        for (const char* text : {"", "\n\n", "not an ini file", "[", "[]", "=\n=\n", "[peer ]\nname=x\n", "\xff\xfe\x00\x01"})
        {
            const PeerBook book = Loaded(text);
            EXPECT_TRUE(book.Paired().empty()) << text;
            EXPECT_TRUE(book.Blocked().empty()) << text;
        }
    }

    TEST(PeerBookCorruption, ATruncatedFileKeepsWhatWasReadable)
    {
        PeerBook source("/nonexistent");
        KnownPeer peer;
        peer.fingerprint = Id;
        peer.name = "desk";
        peer.address = "10.0.0.2";
        peer.port = 2222;
        source.Pair(peer);
        const std::string whole = source.Serialize();
        for (size_t cut = 0; cut <= whole.size(); ++cut)
        {
            const PeerBook book = Loaded(whole.substr(0, cut));
            EXPECT_LE(book.Paired().size(), 1u);
        }
        EXPECT_EQ(Loaded(whole).Paired().size(), 1u);
    }

    TEST(PeerBookCorruption, BadPortsUsersAndIdsAreDroppedNotTrusted)
    {
        const std::string text = "[peer " + Id + "]\nname=a\naddress=10.0.0.9\nport=99999\nuser=-oProxyCommand=x\n"
                                 "[peer short]\nname=b\n[blocked]\nnot-an-id=true\n";
        const PeerBook book = Loaded(text);
        ASSERT_EQ(book.Paired().size(), 1u);
        EXPECT_EQ(book.Paired()[0].port, 0);
        EXPECT_TRUE(book.Paired()[0].user.empty());
        EXPECT_TRUE(book.Blocked().empty());
        EXPECT_FALSE(book.IsPaired("short"));
    }

    TEST(PeerBookCorruption, NegativeAndZeroPortsMeanTheDefault)
    {
        for (const char* port : {"-1", "0", "70000", "abc"})
        {
            const PeerBook book = Loaded("[peer " + Id + "]\nport=" + port + "\n");
            ASSERT_EQ(book.Paired().size(), 1u) << port;
            EXPECT_EQ(book.Paired()[0].port, 0) << port;
        }
    }

    TEST(PeerBookCorruption, SaveThenLoadKeepsEverythingAndTheFileIsPrivate)
    {
        TestSupport::TempDir dir;
        PeerBook book(dir / "peers.ini");
        KnownPeer peer;
        peer.fingerprint = Id;
        peer.name = "desk";
        peer.address = "10.0.0.2";
        peer.user = "me";
        peer.port = 2200;
        book.Pair(peer);
        book.Block(std::string(FingerprintChars, 'd'));
        ASSERT_TRUE(book.Save());
        PeerBook again(dir / "peers.ini");
        again.Load();
        ASSERT_EQ(again.Paired().size(), 1u);
        EXPECT_EQ(again.Paired()[0].port, 2200);
        EXPECT_EQ(again.Paired()[0].user, "me");
        EXPECT_TRUE(again.IsBlocked(std::string(FingerprintChars, 'd')));
        GStatBuf info;
        ASSERT_EQ(g_stat((dir / "peers.ini").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
    }
}
