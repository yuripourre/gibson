#include "WorldEntries.h"

#include "Entries.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        WorldObject Object(ObjectType type, const std::string& id, const std::string& target, float x = 0, float z = 0)
        {
            WorldObject object;
            object.type = type;
            object.id = id;
            object.target = target;
            object.x = x;
            object.z = z;
            return object;
        }
    }

    TEST(WorldEntries, KnowsObjectsByWhatTheyPointAt)
    {
        EXPECT_EQ(ObjectUri(Object(ObjectType::Path, "1", "file:///a")), "file:///a");
        EXPECT_EQ(ObjectUri(Object(ObjectType::Url, "2", "https://x.org")), "https://x.org");
        EXPECT_EQ(ObjectUri(Object(ObjectType::Command, "3", "")), "gibson-command:3");
        EXPECT_EQ(CommandUri("9"), "gibson-command:9");
    }

    TEST(WorldEntries, LooksUpOnlyPaths)
    {
        const std::vector<WorldObject> objects{Object(ObjectType::Url, "1", "https://x.org"), Object(ObjectType::Path, "2", "file:///a"),
            Object(ObjectType::Command, "3", ""), Object(ObjectType::Path, "4", "file:///b")};
        EXPECT_EQ(PathTargets(objects), (std::vector<std::string>{"file:///a", "file:///b"}));
    }

    TEST(WorldEntries, BuildsEntriesInOrder)
    {
        std::vector<WorldObject> objects{Object(ObjectType::Url, "1", "https://www.example.com/x", 1, 2),
            Object(ObjectType::Path, "2", "file:///a", 3, 4), Object(ObjectType::Command, "3", "", 5, 6)};
        objects[2].name = "Deploy";
        Entry stat = TestSupport::MakeEntry("a", Kind::Document);
        stat.uri = "file:///a";
        const WorldEntries world = EntriesForObjects(objects, {stat});
        ASSERT_EQ(world.entries.size(), 3u);
        EXPECT_EQ(world.entries[0].name, "example.com");
        EXPECT_EQ(world.entries[0].kind, Kind::Link);
        EXPECT_EQ(world.entries[1].name, "a");
        EXPECT_EQ(world.entries[1].kind, Kind::Document);
        EXPECT_EQ(world.entries[1].id, "2");
        EXPECT_EQ(world.entries[2].name, "Deploy");
        EXPECT_EQ(world.entries[2].uri, "gibson-command:3");
        EXPECT_EQ(world.positions[1], (std::pair<float, float>{3, 4}));
    }

    TEST(AddGateway, StandsInFrontOfTheFrontRowAtItsLeft)
    {
        WorldEntries world;
        world.entries = {TestSupport::MakeEntry("a", Kind::Document), TestSupport::MakeEntry("b", Kind::Folder)};
        world.positions = {{1, 2}, {-3, -4}};
        AddGateway(world, "file:///home", "home");
        ASSERT_EQ(world.entries.size(), 3u);
        EXPECT_TRUE(world.entries[0].parentDoor);
        EXPECT_EQ(world.entries[0].kind, Kind::Folder);
        EXPECT_EQ(world.entries[0].name, "↑ home");
        EXPECT_EQ(world.entries[0].uri, "file:///home");
        EXPECT_EQ(world.positions[0].first, -3);
        EXPECT_FLOAT_EQ(world.positions[0].second, SnapToGrid(2 + 2.2f));
        EXPECT_EQ(world.positions[1], (std::pair<float, float>{1, 2}));
    }

    TEST(AddGateway, StandsAtTheOriginOfAnEmptyWorld)
    {
        WorldEntries world;
        AddGateway(world, "file:///home", "home");
        ASSERT_EQ(world.positions.size(), 1u);
        EXPECT_EQ(world.positions[0], (std::pair<float, float>{0, 0}));
    }

    TEST(AddGateway, LeavesAPlacedFolderAlone)
    {
        WorldEntries world;
        Entry home = TestSupport::MakeEntry("home", Kind::Folder);
        home.uri = "file:///home";
        world.entries = {home};
        world.positions = {{0, 0}};
        AddGateway(world, "file:///home", "home");
        EXPECT_EQ(world.entries.size(), 1u);
    }

    TEST(WorldEntries, ALabelWinsOverTheFileName)
    {
        std::vector<WorldObject> objects{Object(ObjectType::Path, "1", "file:///a")};
        objects[0].name = "Taxes";
        const WorldEntries world = EntriesForObjects(objects, {TestSupport::MakeEntry("a")});
        EXPECT_EQ(world.entries[0].name, "Taxes");
        // The uri is the object's target, whatever the lookup said.
        EXPECT_EQ(world.entries[0].uri, "file:///a");
    }

    TEST(ParseWorldSpec, ReadsEachForm)
    {
        const auto url = ParseWorldSpec("url|News|news.ycombinator.com");
        ASSERT_TRUE(url);
        EXPECT_EQ(url->type, ObjectType::Url);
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
        EXPECT_EQ(objects[1].type, ObjectType::Path);
        EXPECT_EQ(objects[1].target, "file:///home/b%20c.txt");
        EXPECT_EQ(objects[2].type, ObjectType::Url);
    }

    TEST(KindForMime, SortsFilesIntoKinds)
    {
        EXPECT_EQ(KindForMime("", true), Kind::Folder);
        EXPECT_EQ(KindForMime("application/x-desktop", false), Kind::App);
        EXPECT_EQ(KindForMime("image/png", false), Kind::Image);
        EXPECT_EQ(KindForMime("video/mp4", false), Kind::Video);
        EXPECT_EQ(KindForMime("audio/flac", false), Kind::Audio);
        EXPECT_EQ(KindForMime("application/zip", false), Kind::Archive);
        EXPECT_EQ(KindForMime("application/pdf", false), Kind::Document);
        EXPECT_EQ(KindForMime("application/vnd.oasis.opendocument.text", false), Kind::Document);
        EXPECT_EQ(KindForMime("text/x-c++src", false), Kind::Code);
        EXPECT_EQ(KindForMime("application/octet-stream", false), Kind::Other);
    }

    TEST(SnapToGrid, RoundsToQuarters)
    {
        EXPECT_FLOAT_EQ(SnapToGrid(1.13f), 1.25f);
        EXPECT_FLOAT_EQ(SnapToGrid(-0.1f), 0);
        EXPECT_FLOAT_EQ(SnapToGrid(2.6f), 2.5f);
    }
}
