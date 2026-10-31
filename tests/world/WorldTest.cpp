#include "World.h"

#include "TempDir.h"
#include "Text.h"

#include <gtest/gtest.h>

#include <cmath>

namespace Gibson
{
    namespace
    {
        WorldObject PathAt(const std::string& target, float x, float z)
        {
            WorldObject object;
            object.target = target;
            object.x = x;
            object.z = z;
            return object;
        }
    }

    TEST(World, RoundTripsEveryKindOfObject)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        WorldObject command;
        command.kind = ObjectKinds::Command;
        command.name = "Build";
        command.command = "make -j8 && echo \"done\"";
        command.cwd = "~/src";
        command.x = 1.25f;
        command.z = -3.5f;
        WorldObject url;
        url.kind = ObjectKinds::Url;
        url.target = "https://example.com/a?b=c";
        WorldObject icon;
        icon.kind = ObjectKinds::Unassigned;
        icon.name = "Ship";
        icon.model = "abc123";
        world.Add(PathAt("file:///home/someone/My%20Notes.txt", 0, 0));
        world.Add(command);
        world.Add(url);
        world.Add(icon);

        World copy(dir / "copy.ini");
        ASSERT_TRUE(copy.LoadFromData(world.ToData()));
        ASSERT_EQ(copy.Objects().size(), 4u);
        const WorldObject& loaded = copy.Objects()[1];
        EXPECT_EQ(loaded.kind, ObjectKinds::Command);
        EXPECT_EQ(loaded.name, "Build");
        EXPECT_EQ(loaded.command, "make -j8 && echo \"done\"");
        EXPECT_EQ(loaded.cwd, "~/src");
        EXPECT_FLOAT_EQ(loaded.x, 1.25f);
        EXPECT_FLOAT_EQ(loaded.z, -3.5f);
        EXPECT_EQ(copy.Objects()[0].target, "file:///home/someone/My%20Notes.txt");
        EXPECT_EQ(copy.Objects()[2].kind, ObjectKinds::Url);
        EXPECT_EQ(copy.Objects()[3].kind, ObjectKinds::Unassigned);
        EXPECT_EQ(copy.Objects()[3].model, "abc123");
    }

    TEST(World, SavesAndLoadsItsFile)
    {
        TestSupport::TempDir dir;
        const std::string path = dir / "nested/world.ini";
        {
            World world(path);
            world.Add(PathAt("file:///a", 2, 3));
            world.SaveNow();
        }
        World again(path);
        ASSERT_TRUE(again.Load());
        ASSERT_EQ(again.Objects().size(), 1u);
        EXPECT_EQ(again.Objects()[0].target, "file:///a");
        EXPECT_FALSE(World(dir / "missing.ini").Load());
    }

    TEST(World, ReadsHandEditedFiles)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        ASSERT_TRUE(world.LoadFromData("# my world\n[object 7]\ntype=url\ntarget=https://x.org\nx=nan\n\n[something else]\nkey=1\n"));
        ASSERT_EQ(world.Objects().size(), 1u);
        EXPECT_EQ(world.Objects()[0].id, "7");
        // A bad coordinate becomes 0 rather than poisoning the layout.
        EXPECT_FLOAT_EQ(world.Objects()[0].x, 0);
        // New ids follow the highest loaded one.
        EXPECT_EQ(world.Add(PathAt("file:///b", 0, 0)), "8");
        EXPECT_FALSE(world.LoadFromData("not = a [key file"));
    }

    TEST(World, FindsObjectsByIdAndTarget)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        const std::string id = world.Add(PathAt("file:///a", 0, 0));
        WorldObject command;
        command.kind = ObjectKinds::Command;
        command.target = "file:///b";
        world.Add(command);
        ASSERT_NE(world.Find(id), nullptr);
        EXPECT_EQ(world.Find(id)->target, "file:///a");
        EXPECT_EQ(world.Find("nope"), nullptr);
        EXPECT_NE(world.FindTarget("file:///a"), nullptr);
        // Commands are not found by target.
        EXPECT_EQ(world.FindTarget("file:///b"), nullptr);
    }

    TEST(World, UpdatesMovesAndRemoves)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        const std::string id = world.Add(PathAt("file:///a", 0, 0));
        world.Move(id, 4, 5);
        EXPECT_FLOAT_EQ(world.Find(id)->x, 4);
        WorldObject edited = *world.Find(id);
        edited.name = "Renamed";
        world.Update(edited);
        EXPECT_EQ(world.Find(id)->name, "Renamed");
        world.Remove(id);
        EXPECT_TRUE(world.Objects().empty());
    }

    TEST(World, FreeSpotAvoidsOtherObjects)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        EXPECT_EQ(world.FreeSpot(1, 1), (std::pair<float, float>{1, 1}));
        world.Add(PathAt("file:///a", 0, 0));
        const auto [x, z] = world.FreeSpot(0, 0);
        EXPECT_GE(std::hypot(x, z), 2.3f - 1e-4f);
        // Not much further than it has to be.
        EXPECT_LT(std::hypot(x, z), 4);
    }

    TEST(World, FrontierIsInFrontOfEverything)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        EXPECT_EQ(world.Frontier(), (std::pair<float, float>{0, 0}));
        world.Add(PathAt("file:///a", -2, 0));
        world.Add(PathAt("file:///b", 2, 4));
        const auto [x, z] = world.Frontier();
        EXPECT_FLOAT_EQ(x, 0);
        EXPECT_GT(z, 4);
    }

    TEST(World, FreeSpotOutsideAvoidsThePad)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        world.Add(PathAt("file:///a", 0, 0));
        const auto spot = world.FreeSpotOutside(0, 4.5f, -1, 1, 3, 6);
        EXPECT_TRUE(spot.first < -1 || spot.first > 1 || spot.second < 3 || spot.second > 6);
    }

    TEST(World, ASharedCommandStaysSharedAfterASave)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        WorldObject shared;
        shared.kind = ObjectKinds::Command;
        shared.name = "Build";
        shared.command = "make";
        shared.shared = true;
        WorldObject kept = shared;
        kept.shared = false;
        world.Add(shared);
        world.Add(kept);
        const std::string data = world.ToData();
        EXPECT_NE(data.find("shared=true"), std::string::npos);

        World copy(dir / "copy.ini");
        ASSERT_TRUE(copy.LoadFromData(data));
        EXPECT_TRUE(copy.Objects()[0].shared);
        EXPECT_FALSE(copy.Objects()[1].shared);
        // A key the kind owns is not kept twice as an unknown one.
        EXPECT_TRUE(copy.Objects()[0].properties.empty());
    }

    TEST(World, TellsWhenObjectsAreAddedChangedRemovedOrLoadedButNotMoved)
    {
        TestSupport::TempDir dir;
        World world(dir / "world.ini");
        int changes = 0;
        world.SetChanged([&] { ++changes; });
        const std::string id = world.Add(PathAt("file:///a", 0, 0));
        EXPECT_EQ(changes, 1);
        world.Move(id, 4, 5);
        EXPECT_EQ(changes, 1);
        WorldObject edited = *world.Find(id);
        edited.name = "x";
        world.Update(edited);
        EXPECT_EQ(changes, 2);
        world.Remove(id);
        EXPECT_EQ(changes, 3);
        ASSERT_TRUE(world.LoadFromData(world.ToData()));
        EXPECT_EQ(changes, 4);
    }
}
