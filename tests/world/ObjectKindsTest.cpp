#include "World.h"
#include "WorldEntries.h"

#include "Entries.h"
#include "TempDir.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::TestFormats;

    namespace
    {
        constexpr const char* NoteId = "note";
        constexpr const char* TextKey = "text";

        // A kind the world does not ship with: a sticky note with its own text.
        class NoteKind : public ObjectKind
        {
        public:
            std::string_view Id() const override { return NoteId; }
            bool HasTarget() const override { return false; }
            std::string Uri(const WorldObject& object) const override { return "note:" + object.id; }
            void Describe(const WorldObject& object, Entry& entry, const FormatRegistry& formats) const override
            {
                entry.format = formats.ByName("document");
                entry.name = "Note " + object.id;
            }
            std::optional<std::string> CopyText(const WorldObject& object) const override { return object.properties.at(TextKey); }
            void Load(ObjectFields& fields, WorldObject& object) const override
            {
                if (const auto found = fields.find(TextKey); found != fields.end())
                {
                    object.properties[TextKey] = found->second;
                    fields.erase(found);
                }
            }
            void Save(const WorldObject& object, ObjectFields& fields) const override
            {
                const auto found = object.properties.find(TextKey);
                if (found != object.properties.end())
                {
                    fields[std::string{"note-"} + TextKey] = found->second;
                }
            }
        };

        ObjectKindRegistry KindsWithNotes()
        {
            ObjectKindRegistry kinds = MakeBuiltinKinds();
            kinds.Add(std::make_unique<NoteKind>());
            return kinds;
        }
    }

    TEST(ObjectKindRegistry, KnowsTheBuiltinKinds)
    {
        const ObjectKindRegistry& kinds = BuiltinKinds();
        for (const char* id : {ObjectKinds::Path, ObjectKinds::Url, ObjectKinds::Command, ObjectKinds::Unassigned})
        {
            ASSERT_NE(kinds.Find(id), nullptr) << id;
            EXPECT_EQ(kinds.Find(id)->Id(), id);
        }
        EXPECT_FALSE(kinds.Knows(NoteId));
    }

    TEST(ObjectKindRegistry, AnUnknownKindActsAsAPath)
    {
        const ObjectKindRegistry& kinds = BuiltinKinds();
        EXPECT_EQ(kinds.Resolve("from-the-future"), ObjectKinds::Path);
        EXPECT_EQ(kinds.Resolve(ObjectKinds::Url), ObjectKinds::Url);
        WorldObject object;
        object.kind = "from-the-future";
        EXPECT_TRUE(kinds.Of(object).FileBacked());
    }

    TEST(ObjectKindRegistry, KindsDecideWhatTheyPointAtAndWhatIsCopied)
    {
        const ObjectKindRegistry& kinds = BuiltinKinds();
        EXPECT_TRUE(kinds.Of(ObjectKinds::Path).HasTarget());
        EXPECT_TRUE(kinds.Of(ObjectKinds::Url).HasTarget());
        EXPECT_FALSE(kinds.Of(ObjectKinds::Command).HasTarget());
        EXPECT_FALSE(kinds.Of(ObjectKinds::Unassigned).HasTarget());

        WorldObject object;
        object.target = "file:///a";
        object.command = "make";
        EXPECT_EQ(kinds.Of(ObjectKinds::Path).CopyText(object), std::nullopt);
        EXPECT_EQ(kinds.Of(ObjectKinds::Url).CopyText(object), "file:///a");
        EXPECT_EQ(kinds.Of(ObjectKinds::Command).CopyText(object), "make");
        EXPECT_EQ(kinds.Of(ObjectKinds::Unassigned).CopyText(object), "");
    }

    TEST(ObjectKinds, ANewKindKeepsItsOwnKeysInTheWorldFile)
    {
        const ObjectKindRegistry kinds = KindsWithNotes();
        TestSupport::TempDir dir;
        World world(dir / "world.ini", kinds);
        WorldObject note;
        note.kind = NoteId;
        note.properties[TextKey] = "buy milk";
        world.Add(note);

        const std::string data = world.ToData();
        EXPECT_NE(data.find("type=note"), std::string::npos);
        EXPECT_NE(data.find("note-text=buy milk"), std::string::npos);

        World copy(dir / "copy.ini", kinds);
        ASSERT_TRUE(copy.LoadFromData(data));
        ASSERT_EQ(copy.Objects().size(), 1u);
        EXPECT_EQ(copy.Objects()[0].kind, NoteId);
        // Its own key came back through the kind's Load.
        EXPECT_EQ(copy.Objects()[0].properties.at("note-text"), "buy milk");
    }

    TEST(ObjectKinds, KeysNobodyKnowsSurviveASave)
    {
        World world("unused.ini");
        ASSERT_TRUE(world.LoadFromData("[object 1]\ntype=path\ntarget=file:///a\nfuture-key=kept\nx=1.00\nz=2.00\n"));
        ASSERT_EQ(world.Objects().size(), 1u);
        EXPECT_EQ(world.Objects()[0].properties.at("future-key"), "kept");
        EXPECT_NE(world.ToData().find("future-key=kept"), std::string::npos);
    }

    TEST(ObjectKinds, AnUnknownTypeInTheFileLoadsAsAPath)
    {
        World world("unused.ini");
        ASSERT_TRUE(world.LoadFromData("[object 1]\ntype=hologram\ntarget=file:///a\n"));
        EXPECT_EQ(world.Objects()[0].kind, ObjectKinds::Path);
    }

    TEST(ObjectKinds, ANewKindDescribesItsEntryAndIsNotLookedUpOnDisk)
    {
        const ObjectKindRegistry kinds = KindsWithNotes();
        WorldObject note;
        note.id = "7";
        note.kind = NoteId;
        note.x = 2;
        note.z = 3;
        WorldObject path;
        path.id = "8";
        path.target = "file:///a";
        EXPECT_EQ(PathTargets({note, path}, kinds), (std::vector<std::string>{"file:///a"}));

        Entry stat = TestSupport::MakeEntry("a", "document");
        stat.uri = "file:///a";
        const WorldEntries world = EntriesForObjects({note, path}, {stat}, TestFormats(), kinds);
        ASSERT_EQ(world.entries.size(), 2u);
        EXPECT_EQ(world.entries[0].uri, "note:7");
        EXPECT_EQ(world.entries[0].name, "Note 7");
        EXPECT_EQ(world.entries[1].name, "a");
    }

    TEST(World, FindTargetSkipsKindsWithoutATarget)
    {
        World world("unused.ini");
        WorldObject command;
        command.kind = ObjectKinds::Command;
        command.target = "file:///a";
        world.Add(command);
        EXPECT_EQ(world.FindTarget("file:///a"), nullptr);
        WorldObject path;
        path.target = "file:///a";
        world.Add(path);
        ASSERT_NE(world.FindTarget("file:///a"), nullptr);
        EXPECT_EQ(world.FindTarget("file:///a")->kind, ObjectKinds::Path);
    }
}
