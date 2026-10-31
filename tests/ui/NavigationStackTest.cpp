#include "NavigationStack.h"

#include "ShareUri.h"
#include "WorldLoader.h"
#include "Wire.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        const Folder WorldFolder{"gibson:world", "World"};
        constexpr const char* Home = "/home/me";
        // A valid fingerprint: lowercase hex of the full length.
        const std::string Fingerprint(FingerprintChars, 'a');

        NavigationStack Stack()
        {
            NavigationStack stack{Home, [](const std::string& fingerprint) { return "Laptop-" + ShortFingerprint(fingerprint); }};
            stack.Reset(WorldFolder);
            return stack;
        }
    }

    TEST(NavigationStack, StartsInTheWorld)
    {
        const NavigationStack stack = Stack();
        EXPECT_TRUE(stack.InWorld());
        EXPECT_EQ(stack.Crumbs(), (std::vector<std::string>{"World"}));
        EXPECT_EQ(stack.Top().uri, WorldFolder.uri);
    }

    TEST(NavigationStack, ARoomUnderHomeIsAChainFromHome)
    {
        NavigationStack stack = Stack();
        stack.Set(stack.StackFor("file:///home/me/Pictures/Trip", "Trip"));
        EXPECT_FALSE(stack.InWorld());
        EXPECT_EQ(stack.Crumbs(), (std::vector<std::string>{"World", "Home", "Pictures", "Trip"}));
    }

    TEST(NavigationStack, UpGoesToTheParentRoom)
    {
        NavigationStack stack = Stack();
        stack.Set(stack.StackFor("file:///home/me/Pictures/Trip", "Trip"));
        const NavigationStack::Ascent ascent = stack.Ascend(1);
        EXPECT_EQ(ascent.stack.back().name, "Pictures");
        EXPECT_EQ(ascent.leaving, "file:///home/me/Pictures/Trip");
    }

    TEST(NavigationStack, UpSeveralLevelsLeavesTheRoomBelowTheTarget)
    {
        NavigationStack stack = Stack();
        stack.Set(stack.StackFor("file:///home/me/Pictures/Trip", "Trip"));
        const NavigationStack::Ascent ascent = stack.Ascend(2);
        EXPECT_EQ(ascent.stack.back().name, "Home");
        EXPECT_EQ(ascent.leaving, "file:///home/me/Pictures");
    }

    TEST(NavigationStack, UpIsLimitedToTheWorld)
    {
        NavigationStack stack = Stack();
        stack.Set(stack.StackFor("file:///home/me/Pictures", "Pictures"));
        const NavigationStack::Ascent ascent = stack.Ascend(10);
        EXPECT_TRUE(ascent.stack.size() <= 2);
        EXPECT_EQ(ascent.stack.front().uri, WorldFolder.uri);
    }

    TEST(NavigationStack, AnotherComputersRoomHasItsNameAndPath)
    {
        NavigationStack stack = Stack();
        const std::vector<Folder> peer = stack.PeerStackFor(MakeShareUri(Fingerprint, "docs/notes"));
        ASSERT_EQ(peer.size(), 4u);
        EXPECT_EQ(peer[1].name, "Laptop-" + ShortFingerprint(Fingerprint));
        EXPECT_EQ(peer[2].name, "docs");
        EXPECT_EQ(peer[3].name, "notes");
        stack.Set(peer);
        // Up from a remote room is one folder, not the real file system's parent.
        EXPECT_EQ(stack.UpStack().back().name, "docs");
    }

    TEST(NavigationStack, ShareUrisGoThroughThePeerStack)
    {
        const NavigationStack stack = Stack();
        EXPECT_EQ(stack.StackFor(MakeShareUri(Fingerprint, "a")).size(), 3u);
    }

    TEST(WorldLoader, ModelKeysAreUniqueAndSkipDefaults)
    {
        std::vector<WorldObject> objects(4);
        objects[0].model = "one";
        objects[1].model = "";
        objects[2].model = "two";
        objects[3].model = "one";
        EXPECT_EQ(WorldLoader::ModelKeys(objects), (std::vector<std::string>{"one", "two"}));
    }
}
