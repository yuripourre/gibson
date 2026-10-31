#include "Arrival.h"
#include "HeldKeys.h"
#include "Places.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::MakeEntry;
    using TestSupport::TestFormats;

    TEST(HeldKeys, WasdGlidesAndOppositesCancel)
    {
        HeldKeys keys;
        EXPECT_FALSE(keys.Wanted().Moving());
        EXPECT_TRUE(keys.Press(GDK_KEY_w));
        EXPECT_FALSE(keys.Press(GDK_KEY_W));
        EXPECT_FLOAT_EQ(keys.Wanted().forward, 1);
        keys.Press(GDK_KEY_s);
        EXPECT_FLOAT_EQ(keys.Wanted().forward, 0);
        keys.Press(GDK_KEY_d);
        keys.Press(GDK_KEY_q);
        keys.Press(GDK_KEY_space);
        const HeldKeys::Glide glide = keys.Wanted();
        EXPECT_FLOAT_EQ(glide.strafe, 1);
        EXPECT_FLOAT_EQ(glide.turn, -1);
        EXPECT_FLOAT_EQ(glide.rise, 1);
        EXPECT_FALSE(glide.fast);
        keys.Press(GDK_KEY_Shift_L);
        EXPECT_TRUE(keys.Wanted().fast);
        EXPECT_TRUE(keys.Release(GDK_KEY_D));
        EXPECT_FLOAT_EQ(keys.Wanted().strafe, 0);
        EXPECT_FALSE(keys.Release(GDK_KEY_a));
        keys.Clear();
        EXPECT_FALSE(keys.Wanted().Moving());
    }

    TEST(Arrival, StartsFurtherOutOrCloserInThenFliesHome)
    {
        const CameraPose home{{1, 0, 2}, 1, 0.8f, 20};
        EXPECT_GT(ArrivalStart(home, Arrival::Start).radius, home.radius);
        EXPECT_GT(ArrivalStart(home, Arrival::Up).radius, ArrivalStart(home, Arrival::Start).radius);
        EXPECT_LT(ArrivalStart(home, Arrival::Enter).radius, home.radius);
        EXPECT_FLOAT_EQ(ArrivalStart(home, Arrival::Enter).target.x, 1);
        EXPECT_GT(ArrivalSeconds(Arrival::Start), ArrivalSeconds(Arrival::Enter));
    }

    TEST(RoomEntries, PutsTheWayOutFirstThenFoldersThenFiles)
    {
        const auto entries = RoomEntries({MakeEntry("b.txt"), MakeEntry("Zeta", "folder"), MakeEntry("a.txt")}, {"file:///home", "home"}, TestFormats());
        ASSERT_EQ(entries.size(), 4u);
        EXPECT_EQ(entries[0].name, "↑ home");
        EXPECT_EQ(entries[0].uri, "file:///home");
        EXPECT_EQ(TestFormats().RoleOf(entries[0]), Role::Gateway);
        EXPECT_EQ(entries[1].name, "Zeta");
        EXPECT_EQ(entries[2].name, "a.txt");
    }

    TEST(WorldScene, AddsAGatewayAboveTheRoot)
    {
        WorldObject link;
        link.id = "1";
        link.kind = ObjectKinds::Url;
        link.target = "https://example.com";
        const WorldEntries world = WorldScene({link}, {}, "/tmp/somewhere/Desktop", TestFormats());
        ASSERT_EQ(world.entries.size(), 2u);
        EXPECT_EQ(TestFormats().RoleOf(world.entries[0]), Role::Gateway);
        EXPECT_EQ(world.entries[0].uri, "file:///tmp/somewhere");
        EXPECT_EQ(TestFormats().RoleOf(world.entries[1]), Role::Link);
        // The file system's root has nothing above it.
        EXPECT_EQ(WorldScene({link}, {}, "/", TestFormats()).entries.size(), 1u);
    }

    TEST(DestinationFor, AFolderOpensAFileOpensItsFolder)
    {
        const Destination folder = DestinationFor("file:///home/me/Pictures", FormatTraits{Role::Container});
        EXPECT_TRUE(folder.valid);
        EXPECT_EQ(folder.folderUri, "file:///home/me/Pictures");
        EXPECT_TRUE(folder.focusUri.empty());
        const Destination file = DestinationFor("file:///home/me/notes.txt", FormatTraits{});
        EXPECT_TRUE(file.valid);
        EXPECT_EQ(file.folderUri, "file:///home/me");
        EXPECT_EQ(file.focusUri, "file:///home/me/notes.txt");
        EXPECT_FALSE(DestinationFor("file:///", FormatTraits{}).valid);
    }

    TEST(FilterListedForPad, SkipsPathsAlreadyInTheWorld)
    {
        WorldObject pinned;
        pinned.target = "file:///tmp/pinned.txt";
        std::vector<Entry> listed{MakeEntry("pinned.txt"), MakeEntry("free.txt")};
        listed[0].uri = pinned.target;
        listed[1].uri = "file:///tmp/free.txt";
        const auto filtered = FilterListedForPad(std::move(listed), {pinned});
        ASSERT_EQ(filtered.size(), 1u);
        EXPECT_EQ(filtered[0].uri, "file:///tmp/free.txt");
    }

    TEST(ComposeBrowseScene, KeepsTheGatewayAndWorldObjects)
    {
        WorldObject pinned;
        pinned.id = "1";
        pinned.target = "file:///tmp/pinned.txt";
        pinned.x = 0;
        pinned.z = 0;
        WorldEntries world;
        world.entries.push_back(MakeEntry("pinned.txt"));
        world.entries.back().uri = pinned.target;
        world.entries.back().id = pinned.id;
        world.positions.emplace_back(0, 0);
        std::vector<Entry> listed{MakeEntry("pinned.txt"), MakeEntry("only.txt")};
        listed[0].uri = pinned.target;
        listed[1].uri = "file:///tmp/only.txt";
        const BrowseScene scene = ComposeBrowseScene(world, std::move(listed), {WorldUri, "World"}, 0, 8, {pinned}, TestFormats());
        EXPECT_EQ(scene.padStart, 1u);
        ASSERT_EQ(scene.entries.size(), 3u);
        EXPECT_EQ(scene.entries[0].id, "1");
        EXPECT_EQ(TestFormats().RoleOf(scene.entries[1]), Role::Gateway);
        EXPECT_EQ(scene.entries[2].uri, "file:///tmp/only.txt");
        const Item* gateway = LayoutItemFor(scene.padLayout, 1);
        const Item* file = LayoutItemFor(scene.padLayout, 2);
        ASSERT_NE(gateway, nullptr);
        ASSERT_NE(file, nullptr);
        EXPECT_LT(gateway->z, file->z);
    }
}
