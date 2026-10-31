#include "FormatRegistry.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        // Scores a fixed amount for one mime type.
        class FixedMatcher : public FormatMatcher
        {
        public:
            FixedMatcher(std::string mime, int score)
                : m_mime{std::move(mime)}
                , m_score{score}
            {
            }
            int Score(const FileFacts& file) const override { return file.mime == m_mime ? m_score : 0; }

        private:
            std::string m_mime;
            int m_score;
        };

        FileFormat Format(std::string name, std::unique_ptr<FormatMatcher> matcher = nullptr, Role role = Role::File)
        {
            FileFormat format;
            format.name = std::move(name);
            format.traits.role = role;
            format.matcher = std::move(matcher);
            return format;
        }
    }

    TEST(FormatRegistry, TheFallbackIsIdZero)
    {
        FormatRegistry formats{Format("other")};
        EXPECT_EQ(formats.Size(), 1u);
        EXPECT_EQ(formats.Get(0).name, "other");
        EXPECT_EQ(formats.Match({"anything/at-all", "x", false}), 0);
        // A default entry is the fallback.
        EXPECT_EQ(formats.Of(Entry{}).name, "other");
    }

    TEST(FormatRegistry, GivesEachFormatTheNextId)
    {
        FormatRegistry formats{Format("other")};
        EXPECT_EQ(formats.Add(Format("a")), 1);
        EXPECT_EQ(formats.Add(Format("b")), 2);
        EXPECT_EQ(formats.ByName("b"), 2);
        EXPECT_TRUE(formats.Has("a"));
        EXPECT_FALSE(formats.Has("c"));
    }

    TEST(FormatRegistry, RefusesANameTwice)
    {
        FormatRegistry formats{Format("other")};
        formats.Add(Format("a", nullptr, Role::Container));
        EXPECT_EQ(formats.Add(Format("a")), 0);
        EXPECT_EQ(formats.Size(), 2u);
        EXPECT_EQ(formats.Get(1).traits.role, Role::Container);
        EXPECT_EQ(formats.Add(Format("other")), 0);
    }

    TEST(FormatRegistry, TheHighestScoreWinsAndTheEarlierOneOnATie)
    {
        FormatRegistry formats{Format("other")};
        const FormatId low = formats.Add(Format("low", std::make_unique<FixedMatcher>("x/y", 10)));
        const FormatId high = formats.Add(Format("high", std::make_unique<FixedMatcher>("x/y", 50)));
        const FormatId tie = formats.Add(Format("tie", std::make_unique<FixedMatcher>("x/y", 50)));
        EXPECT_EQ(formats.Match({"x/y", "f", false}), high);
        EXPECT_NE(formats.Match({"x/y", "f", false}), tie);
        EXPECT_NE(formats.Match({"x/y", "f", false}), low);
        EXPECT_EQ(formats.Match({"x/z", "f", false}), 0);
    }

    TEST(FormatRegistry, UnknownIdsAndNamesAreTheFallback)
    {
        FormatRegistry formats{Format("other")};
        formats.Add(Format("a"));
        EXPECT_EQ(formats.Get(999).name, "other");
        EXPECT_EQ(formats.ByName("nope"), 0);
        Entry entry;
        entry.format = 999;
        EXPECT_EQ(formats.RoleOf(entry), Role::File);
    }
}

namespace Gibson
{
    TEST(FormatTraits, BehaviourFollowsTheRole)
    {
        const FormatTraits file{Role::File};
        EXPECT_FALSE(file.OpensAsRoom());
        EXPECT_FALSE(file.IsFolder());
        EXPECT_FALSE(file.Runs());
        EXPECT_TRUE(file.Draggable());

        const FormatTraits folder{Role::Container};
        EXPECT_TRUE(folder.OpensAsRoom());
        EXPECT_TRUE(folder.IsFolder());

        const FormatTraits gateway{Role::Gateway};
        EXPECT_TRUE(gateway.OpensAsRoom());
        EXPECT_FALSE(gateway.IsFolder());
        EXPECT_FALSE(gateway.Draggable());
        EXPECT_FALSE(gateway.ChangeableLook());

        EXPECT_TRUE(FormatTraits{Role::Command}.Runs());
        EXPECT_TRUE(FormatTraits{Role::Unassigned}.AwaitsAssignment());
    }
}
