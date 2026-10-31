#include "kinds/ObjectKindUi.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        class FakeKindUi : public ObjectKindUi
        {
        public:
            std::string_view Id() const override { return "fake"; }
            bool CanAsk(AskMode mode) const override { return mode == AskMode::Add; }
            void Ask(GtkWindow*, AskMode, const WorldObject&, const std::string&, AskDone) const override {}
        };
    }

    TEST(ObjectKindUiRegistry, EveryBuiltinKindHasADialogOrALabel)
    {
        const ObjectKindUiRegistry uis = MakeBuiltinKindUis();
        for (const char* id : {ObjectKinds::Path, ObjectKinds::Url, ObjectKinds::Command, ObjectKinds::Unassigned})
        {
            EXPECT_NE(uis.Find(id), nullptr) << id;
        }
    }

    TEST(ObjectKindUiRegistry, OnlyUrlsAndCommandsAreAskedForWhenAdded)
    {
        const ObjectKindUiRegistry uis = MakeBuiltinKindUis();
        EXPECT_TRUE(uis.Find(ObjectKinds::Url)->CanAsk(AskMode::Add));
        EXPECT_TRUE(uis.Find(ObjectKinds::Command)->CanAsk(AskMode::Assign));
        EXPECT_FALSE(uis.Find(ObjectKinds::Path)->CanAsk(AskMode::Add));
        EXPECT_TRUE(uis.Find(ObjectKinds::Path)->CanAsk(AskMode::Edit));
        EXPECT_FALSE(uis.Find(ObjectKinds::Unassigned)->CanAsk(AskMode::Assign));
    }

    TEST(ObjectKindUiRegistry, ANewKindIsAddedOnce)
    {
        ObjectKindUiRegistry uis = MakeBuiltinKindUis();
        EXPECT_EQ(uis.Find("fake"), nullptr);
        EXPECT_TRUE(uis.Add(std::make_unique<FakeKindUi>()));
        EXPECT_FALSE(uis.Add(std::make_unique<FakeKindUi>()));
        EXPECT_NE(uis.Find("fake"), nullptr);
        EXPECT_EQ(uis.All().size(), 5u);
    }
}
