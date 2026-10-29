#include "views/CommandView.h"
#include "views/FileView.h"
#include "views/FolderView.h"
#include "views/GatewayView.h"
#include "views/LinkView.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        std::vector<std::string> Actions(const Menu& menu)
        {
            std::vector<std::string> actions;
            for (const MenuSection& section : menu)
            {
                for (const MenuItem& item : section)
                {
                    actions.push_back(item.action);
                }
            }
            return actions;
        }

        bool Offers(const Menu& menu, const std::string& action)
        {
            const auto actions = Actions(menu);
            return std::find(actions.begin(), actions.end(), action) != actions.end();
        }
    }

    TEST(FileView, ShowsSizeDateAndWhereALinkPoints)
    {
        Entry entry;
        entry.size = 2.5e6;
        EXPECT_EQ(FileView{}.Describe(entry, {}), "2.5 MB");
        entry.mtime = 900;
        EXPECT_NE(FileView{}.Describe(entry, {1000, "", ""}).find("2.5 MB  ·  Today"), std::string::npos);
        entry.symlinkTarget = "../elsewhere";
        EXPECT_NE(FileView{}.Describe(entry, {1000, "", ""}).find("\nLinks to ../elsewhere"), std::string::npos);
    }

    TEST(FileView, AMissingFileSaysWhereItWas)
    {
        Entry entry;
        entry.uri = "file:///home/someone/gone.txt";
        entry.missing = true;
        EXPECT_EQ(FileView{}.Describe(entry, {}), "Missing: /home/someone/gone.txt");
    }

    TEST(FileView, TrashesInRoomsAndRemovesFromTheWorld)
    {
        const Menu room = FileView{}.ItemMenu(Place::Room), world = FileView{}.ItemMenu(Place::World);
        EXPECT_TRUE(Offers(room, "trash"));
        EXPECT_TRUE(Offers(room, "add-to-world"));
        EXPECT_FALSE(Offers(room, "remove"));
        EXPECT_TRUE(Offers(world, "remove"));
        EXPECT_TRUE(Offers(world, "edit"));
        EXPECT_FALSE(Offers(world, "trash"));
        EXPECT_EQ(Actions(room).front(), "open");
        EXPECT_TRUE(Offers(room, "show-in-files"));
    }

    TEST(FolderView, CountsItsItemsAndOpensInTheFileManager)
    {
        Entry entry;
        entry.childCount = 1;
        EXPECT_EQ(FolderView{}.Describe(entry, {}), "1 item");
        entry.childCount = 12;
        EXPECT_EQ(FolderView{}.Describe(entry, {}), "12 items");
        entry.childCount = 100;
        EXPECT_EQ(FolderView{}.Describe(entry, {}), "100+ items");
        const Menu room = FolderView{}.ItemMenu(Place::Room);
        EXPECT_EQ(room.front()[1].label, "Open in _Files");
        const auto actions = Actions(room);
        EXPECT_EQ(std::count(actions.begin(), actions.end(), "show-in-files"), 1);
    }

    TEST(LinkView, ShowsItsAddress)
    {
        Entry entry;
        entry.uri = "https://example.com/x";
        EXPECT_EQ(LinkView{}.Describe(entry, {}), "https://example.com/x");
        const Menu menu = LinkView{}.ItemMenu(Place::World);
        EXPECT_EQ(menu.back().front().label, "_Copy Address");
        EXPECT_FALSE(Offers(menu, "trash"));
    }

    TEST(CommandView, SaysHowItsLastRunWent)
    {
        EXPECT_EQ(CommandView{}.Describe({}, {0, "make", ""}), "make\nDouble-click to run it in a terminal");
        EXPECT_EQ(CommandView{}.Describe({}, {0, "make", "Exited with 1, 45s ago"}), "make\nExited with 1, 45s ago");
        const Menu menu = CommandView{}.ItemMenu(Place::World);
        EXPECT_EQ(menu.front().front().label, "_Run");
        EXPECT_EQ(menu.back().front().label, "_Copy Command");
    }

    TEST(GatewayView, SaysWhereItLeadsAndCanOnlyBeOpened)
    {
        Entry entry;
        entry.uri = "file:///home/someone";
        EXPECT_EQ(GatewayView{}.Describe(entry, {}), "Up to /home/someone");
        entry.uri = WorldUri;
        EXPECT_EQ(GatewayView{}.Describe(entry, {}), "Back to the world");
        EXPECT_EQ(Actions(GatewayView{}.ItemMenu(Place::Room)), (std::vector<std::string>{"open"}));
        EXPECT_EQ(Actions(GatewayView{}.ItemMenu(Place::World)), (std::vector<std::string>{"open"}));
    }
}
