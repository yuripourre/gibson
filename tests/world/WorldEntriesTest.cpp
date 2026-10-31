#include "WorldEntries.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::TestFormats;
    namespace
    {
        WorldObject Object(const char* type, const std::string& id, const std::string& target, float x = 0, float z = 0)
        {
            WorldObject object;
            object.kind = type;
            object.id = id;
            object.target = target;
            object.x = x;
            object.z = z;
            return object;
        }
    }

    TEST(WorldEntries, KnowsObjectsByWhatTheyPointAt)
    {
        EXPECT_EQ(ObjectUri(Object(ObjectKinds::Path, "1", "file:///a")), "file:///a");
        EXPECT_EQ(ObjectUri(Object(ObjectKinds::Url, "2", "https://x.org")), "https://x.org");
        EXPECT_EQ(ObjectUri(Object(ObjectKinds::Command, "3", "")), "gibson-command:3");
        EXPECT_EQ(ObjectUri(Object(ObjectKinds::Unassigned, "5", "")), "gibson-unassigned:5");
        EXPECT_EQ(CommandUri("9"), "gibson-command:9");
    }

    TEST(WorldEntries, LooksUpOnlyPaths)
    {
        const std::vector<WorldObject> objects{Object(ObjectKinds::Url, "1", "https://x.org"), Object(ObjectKinds::Path, "2", "file:///a"),
            Object(ObjectKinds::Command, "3", ""), Object(ObjectKinds::Path, "4", "file:///b")};
        EXPECT_EQ(PathTargets(objects), (std::vector<std::string>{"file:///a", "file:///b"}));
    }

    TEST(WorldEntries, BuildsEntriesInOrder)
    {
        std::vector<WorldObject> objects{Object(ObjectKinds::Url, "1", "https://www.example.com/x", 1, 2),
            Object(ObjectKinds::Path, "2", "file:///a", 3, 4), Object(ObjectKinds::Command, "3", "", 5, 6)};
        objects[2].name = "Deploy";
        Entry stat = TestSupport::MakeEntry("a", "document");
        stat.uri = "file:///a";
        const WorldEntries world = EntriesForObjects(objects, {stat}, TestFormats());
        ASSERT_EQ(world.entries.size(), 3u);
        EXPECT_EQ(world.entries[0].name, "example.com");
        EXPECT_EQ(TestFormats().Of(world.entries[0]).name, "link");
        EXPECT_EQ(world.entries[1].name, "a");
        EXPECT_EQ(TestFormats().Of(world.entries[1]).name, "document");
        EXPECT_EQ(world.entries[1].id, "2");
        EXPECT_EQ(world.entries[2].name, "Deploy");
        EXPECT_EQ(world.entries[2].uri, "gibson-command:3");
        EXPECT_EQ(world.positions[1], (std::pair<float, float>{3, 4}));
    }

    TEST(AddGateway, StandsInFrontOfTheFrontRowAtItsLeft)
    {
        WorldEntries world;
        world.entries = {TestSupport::MakeEntry("a", "document"), TestSupport::MakeEntry("b", "folder")};
        world.positions = {{1, 2}, {-3, -4}};
        AddGateway(world, "file:///home", "home", TestFormats());
        ASSERT_EQ(world.entries.size(), 3u);
        EXPECT_EQ(TestFormats().Of(world.entries[0]).name, "gateway");
        EXPECT_EQ(world.entries[0].name, "↑ home");
        EXPECT_EQ(world.entries[0].uri, "file:///home");
        EXPECT_EQ(world.positions[0].first, -3);
        EXPECT_FLOAT_EQ(world.positions[0].second, SnapToGrid(2 + 2.2f));
        EXPECT_EQ(world.positions[1], (std::pair<float, float>{1, 2}));
    }

    TEST(AddGateway, StandsAtTheOriginOfAnEmptyWorld)
    {
        WorldEntries world;
        AddGateway(world, "file:///home", "home", TestFormats());
        ASSERT_EQ(world.positions.size(), 1u);
        EXPECT_EQ(world.positions[0], (std::pair<float, float>{0, 0}));
    }

    TEST(AddGateway, LeavesAPlacedFolderAlone)
    {
        WorldEntries world;
        Entry home = TestSupport::MakeEntry("home", "folder");
        home.uri = "file:///home";
        world.entries = {home};
        world.positions = {{0, 0}};
        AddGateway(world, "file:///home", "home", TestFormats());
        EXPECT_EQ(world.entries.size(), 1u);
    }

    TEST(WorldEntries, ALabelWinsOverTheFileName)
    {
        std::vector<WorldObject> objects{Object(ObjectKinds::Path, "1", "file:///a")};
        objects[0].name = "Taxes";
        const WorldEntries world = EntriesForObjects(objects, {TestSupport::MakeEntry("a")}, TestFormats());
        EXPECT_EQ(world.entries[0].name, "Taxes");
        // The uri is the object's target, whatever the lookup said.
        EXPECT_EQ(world.entries[0].uri, "file:///a");
    }

    TEST(ParseWorldSpec, ReadsEachForm)
    {
        const auto url = ParseWorldSpec("url|News|news.ycombinator.com");
        ASSERT_TRUE(url);
        EXPECT_EQ(url->kind, ObjectKinds::Url);
        EXPECT_EQ(url->target, "https://news.ycombinator.com");
        const auto command = ParseWorldSpec("command|Top|htop -d 5|/tmp");
        ASSERT_TRUE(command);
        EXPECT_EQ(command->command, "htop -d 5");
        EXPECT_EQ(command->cwd, "/tmp");
        EXPECT_EQ(ParseWorldSpec("command|Top|htop")->cwd, "");
        EXPECT_EQ(ParseWorldSpec("path|file:///a")->target, "file:///a");
        EXPECT_FALSE(ParseWorldSpec("url|only a name"));
        EXPECT_FALSE(ParseWorldSpec("tree|x|y"));
    }

    TEST(ObjectsForDrop, SortsPathsFromLinks)
    {
        const auto objects = ObjectsForDrop({"file:///home/a.txt", "/home/b c.txt", "https://example.com", "just text"});
        ASSERT_EQ(objects.size(), 3u);
        EXPECT_EQ(objects[0].target, "file:///home/a.txt");
        EXPECT_EQ(objects[1].kind, ObjectKinds::Path);
        EXPECT_EQ(objects[1].target, "file:///home/b%20c.txt");
        EXPECT_EQ(objects[2].kind, ObjectKinds::Url);
    }

    TEST(SnapToGrid, RoundsToQuarters)
    {
        EXPECT_FLOAT_EQ(SnapToGrid(1.13f), 1.25f);
        EXPECT_FLOAT_EQ(SnapToGrid(-0.1f), 0);
        EXPECT_FLOAT_EQ(SnapToGrid(2.6f), 2.5f);
    }

    TEST(SplitModelDrops, SeparatesModelsFromOtherItems)
    {
        const SplitDrops split = SplitModelDrops({"file:///a/model.stl", "https://x.org", "file:///b.txt"});
        ASSERT_EQ(split.models.size(), 1u);
        EXPECT_EQ(split.other.size(), 2u);
    }
}
