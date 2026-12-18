// peers.ini is read at every start. A damaged one must never stop Gibson, and must not
// let a malformed entry become a paired computer.

#include "PeerBook.h"

#include "TempDir.h"
#include "Wire.h"

#include <gtest/gtest.h>

#include <glib/gstdio.h>
#include <unistd.h>

namespace Gibson
{
    namespace
    {
        const std::string Id(PeerIdChars, 'c');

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

    TEST(PeerBookCorruption, AnAddressThatCouldBeAnOptionOrIsNotPlainIsDropped)
    {
        for (const char* bad : {"-oProxyCommand=x", "a b", "host;rm", "host`id`", "$(id)", "a\\tb"})
        {
            const PeerBook book = Loaded("[peer " + Id + "]\naddress=" + bad + "\n");
            ASSERT_EQ(book.Paired().size(), 1u) << bad;
            EXPECT_TRUE(book.Paired()[0].address.empty()) << bad;
        }
        for (const char* good : {"10.0.0.2", "fe80::1", "desk.local", "my-host_1"})
        {
            const PeerBook book = Loaded("[peer " + Id + "]\naddress=" + good + "\n");
            ASSERT_EQ(book.Paired().size(), 1u);
            EXPECT_EQ(book.Paired()[0].address, good);
        }
        EXPECT_FALSE(ValidDialAddress(std::string(300, 'a')));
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
        peer.hasIsland = true;
        peer.islandX = -4.5f;
        peer.islandZ = 12.25f;
        book.Pair(peer);
        book.Block(std::string(PeerIdChars, 'd'));
        ASSERT_TRUE(book.Save());
        PeerBook again(dir / "peers.ini");
        again.Load();
        ASSERT_EQ(again.Paired().size(), 1u);
        EXPECT_EQ(again.Paired()[0].port, 2200);
        EXPECT_EQ(again.Paired()[0].user, "me");
        EXPECT_TRUE(again.Paired()[0].hasIsland);
        EXPECT_FLOAT_EQ(again.Paired()[0].islandX, -4.5f);
        EXPECT_FLOAT_EQ(again.Paired()[0].islandZ, 12.25f);
        EXPECT_TRUE(again.IsBlocked(std::string(PeerIdChars, 'd')));
        GStatBuf info;
        ASSERT_EQ(g_stat((dir / "peers.ini").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
    }

    TEST(PeerBookCorruption, PairWithoutAPlaceKeepsTheIsland)
    {
        PeerBook book("/nonexistent/peers.ini");
        KnownPeer peer;
        peer.fingerprint = Id;
        peer.name = "desk";
        peer.address = "10.0.0.2";
        peer.hasIsland = true;
        peer.islandX = 3.0f;
        peer.islandZ = 8.0f;
        book.Pair(peer);
        KnownPeer again;
        again.fingerprint = Id;
        again.name = "desk";
        again.address = "10.0.0.3";
        book.Pair(again);
        ASSERT_EQ(book.Paired().size(), 1u);
        EXPECT_EQ(book.Paired()[0].address, "10.0.0.3");
        EXPECT_TRUE(book.Paired()[0].hasIsland);
        EXPECT_FLOAT_EQ(book.Paired()[0].islandX, 3.0f);
        EXPECT_FLOAT_EQ(book.Paired()[0].islandZ, 8.0f);
    }
}

#include "Identity.h"
#include "PrivateFile.h"

namespace Gibson
{
    TEST(PrivateFile, IsPrivateAndReplacesAtomically)
    {
        TestSupport::TempDir dir;
        const std::string path = dir / "secret";
        ASSERT_TRUE(WritePrivateFile(path, "one"));
        ASSERT_TRUE(WritePrivateFile(path, "two"));
        GStatBuf info;
        ASSERT_EQ(g_stat(path.c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
        gchar* text = nullptr;
        ASSERT_TRUE(g_file_get_contents(path.c_str(), &text, nullptr, nullptr));
        EXPECT_STREQ(text, "two");
        g_free(text);
        EXPECT_NE(g_file_test((path + ".tmp").c_str(), G_FILE_TEST_EXISTS), TRUE);
    }

    TEST(PrivateFile, ALeftoverTemporaryIsReplacedNotFollowed)
    {
        TestSupport::TempDir dir;
        const std::string path = dir / "secret";
        ASSERT_EQ(symlink("/etc/hostname", (path + ".tmp").c_str()), 0);
        ASSERT_TRUE(WritePrivateFile(path, "mine"));
        gchar* text = nullptr;
        ASSERT_TRUE(g_file_get_contents("/etc/hostname", &text, nullptr, nullptr));
        EXPECT_STRNE(text, "mine");
        g_free(text);
    }

    TEST(PrivateFile, SecureRandomIsHexOfTheLengthAskedAndDiffers)
    {
        const std::string a = SecureRandomHex(32);
        const std::string b = SecureRandomHex(32);
        EXPECT_EQ(a.size(), 64u);
        EXPECT_NE(a, b);
        EXPECT_TRUE(ValidPeerId(a));
    }

    TEST(Identity, TheIdFileIsPrivate)
    {
        TestSupport::TempDir dir;
        Identity identity;
        ASSERT_TRUE(identity.LoadOrCreate(dir / "identity"));
        GStatBuf info;
        ASSERT_EQ(g_stat((dir / "identity/id").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
    }
}
