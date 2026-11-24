#include "DeviceInventory.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(DeviceInventory, ParsesAndNeedsAMacOrAddress)
    {
        const auto e = ParseInventoryEntry(R"J({"mac": "F8:4E:17:46:0D:37", "name": "Living Room TV", "model": "KD-50X85J", "notes": "2022"})J");
        ASSERT_TRUE(e);
        EXPECT_EQ(e->mac, "f8:4e:17:46:0d:37"); // lowercased
        EXPECT_EQ(e->name, "Living Room TV");
        EXPECT_EQ(e->model, "KD-50X85J");
        EXPECT_TRUE(ParseInventoryEntry(R"J({"ip": "192.168.50.9", "vendor": "Google"})J"));
        EXPECT_FALSE(ParseInventoryEntry(R"J({"name": "no key"})J"));
    }

    TEST(DeviceInventory, LaysOverADeviceByMacThenAddress)
    {
        const std::vector<InventoryEntry> entries{
            {"f8:4e:17:46:0d:37", "", "Living Room TV", "Sony", "KD-50X85J", "warranty 2025"},
            {"", "192.168.50.9", "Kitchen Nest", "", "", ""},
        };
        NetworkDevice tv;
        tv.address = "192.168.50.225";
        tv.mac = "F8:4E:17:46:0D:37"; // different case still matches
        tv.vendor = "Sony Corporation";
        EXPECT_TRUE(ApplyInventory(entries, tv));
        EXPECT_EQ(tv.name, "Living Room TV");
        EXPECT_EQ(tv.model, "KD-50X85J");
        EXPECT_NE(tv.vendor.find("warranty 2025"), std::string::npos); // notes appended

        NetworkDevice nest;
        nest.address = "192.168.50.9";
        nest.vendor = "Google";
        EXPECT_TRUE(ApplyInventory(entries, nest));
        EXPECT_EQ(nest.name, "Kitchen Nest");
        EXPECT_EQ(nest.vendor, "Google"); // unchanged where the entry is silent

        NetworkDevice other;
        other.address = "192.168.50.50";
        other.mac = "aa:bb:cc:dd:ee:ff";
        EXPECT_FALSE(ApplyInventory(entries, other));
    }
}
