#include "BuiltinFormats.h"
#include "FormatNames.h"

#include <gtest/gtest.h>

#include <set>

namespace Gibson
{
    namespace
    {
        const FormatRegistry& Formats()
        {
            static const FormatRegistry formats = MakeBuiltinFormats();
            return formats;
        }

        std::string NameFor(std::string_view mime, std::string_view name = "file", bool directory = false)
        {
            return Formats().Get(Formats().Match({mime, name, directory})).name;
        }
    }

    TEST(BuiltinFormats, SortFilesByMimeType)
    {
        EXPECT_EQ(NameFor("", "x", true), "folder");
        EXPECT_EQ(NameFor("application/x-desktop"), "app");
        EXPECT_EQ(NameFor("image/png"), "image");
        EXPECT_EQ(NameFor("video/mp4"), "video");
        EXPECT_EQ(NameFor("audio/flac"), "audio");
        EXPECT_EQ(NameFor("application/zip"), "archive");
        EXPECT_EQ(NameFor("application/vnd.debian.binary-package"), "archive");
        EXPECT_EQ(NameFor("application/pdf"), "document");
        EXPECT_EQ(NameFor("application/vnd.oasis.opendocument.text"), "document");
        EXPECT_EQ(NameFor("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"), "document");
        EXPECT_EQ(NameFor("application/vnd.ms-excel"), "document");
        EXPECT_EQ(NameFor("text/x-c++src"), "code");
        EXPECT_EQ(NameFor("application/json"), "code");
        EXPECT_EQ(NameFor("application/octet-stream"), "other");
    }

    TEST(BuiltinFormats, ExactTypesBeatPrefixes)
    {
        // text/plain is a document even though other text/x- types are code.
        EXPECT_EQ(NameFor("text/plain"), "document");
        EXPECT_EQ(NameFor("text/x-python"), "code");
        // A folder is a folder whatever its type says.
        EXPECT_EQ(NameFor("image/png", "pics", true), "folder");
    }

    TEST(BuiltinFormats, WorldOnlyFormatsNeverMatchAFile)
    {
        for (std::string_view name : {FormatNames::Link, FormatNames::Command, FormatNames::Unassigned, FormatNames::Gateway})
        {
            ASSERT_TRUE(Formats().Has(name));
            EXPECT_EQ(Formats().Get(Formats().ByName(name)).matcher, nullptr) << name;
        }
        EXPECT_NE(NameFor("x-scheme-handler/https"), "link");
    }

    TEST(BuiltinFormats, EveryFormatHasAModelAndAView)
    {
        std::set<std::string> names;
        for (FormatId id = 0; id < Formats().Size(); ++id)
        {
            const FileFormat& format = Formats().Get(id);
            EXPECT_NE(format.model, nullptr) << format.name;
            EXPECT_NE(format.view, nullptr) << format.name;
            EXPECT_TRUE(names.insert(format.name).second) << format.name;
        }
        EXPECT_EQ(Formats().Get(0).name, "other");
        EXPECT_EQ(names.size(), 13u);
    }

    TEST(BuiltinFormats, RolesAndWhatToFetch)
    {
        const auto traits = [](std::string_view name) { return Formats().Get(Formats().ByName(name)).traits; };
        EXPECT_EQ(traits("folder").role, Role::Container);
        EXPECT_EQ(traits("link").role, Role::Link);
        EXPECT_EQ(traits("command").role, Role::Command);
        EXPECT_EQ(traits("gateway").role, Role::Gateway);
        EXPECT_EQ(traits("document").role, Role::File);
        EXPECT_TRUE(traits("image").thumbnail);
        EXPECT_FALSE(traits("video").thumbnail);
        EXPECT_TRUE(traits("app").appIcon);
        EXPECT_FALSE(traits("image").appIcon);
    }

    TEST(BuiltinFormats, EachKindHasItsOwnColor)
    {
        std::set<std::tuple<float, float, float>> bodies;
        for (std::string_view name : {"folder", "image", "video", "audio", "document", "code", "archive", "app", "other", "link", "command"})
        {
            const Vec3 body = Formats().Get(Formats().ByName(name)).model->Colors(true).body;
            EXPECT_TRUE(bodies.insert({body.x, body.y, body.z}).second) << name;
        }
    }
}
