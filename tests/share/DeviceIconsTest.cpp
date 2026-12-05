#include "DeviceIcons.h"
#include "VecMath.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        NetworkDevice Named(const std::string& name, const std::string& vendor = {})
        {
            NetworkDevice device;
            device.name = name;
            device.vendor = vendor;
            return device;
        }
    }

    TEST(DeviceIcons, ARuleNeedsAnIdAModelAndAWordOrAKind)
    {
        const auto iphone = ParseDeviceIcon("id=iphone\nwords=iPhone\nmodel=icons/devices/iphone.glb\n");
        ASSERT_TRUE(iphone);
        EXPECT_EQ(iphone->id, "iphone");
        EXPECT_EQ(iphone->words, (std::vector<std::string>{"iphone"}));
        EXPECT_EQ(iphone->model, "icons/devices/iphone.glb");
        EXPECT_FLOAT_EQ(iphone->yaw, 0);
        const auto turned = ParseDeviceIcon("id=iphone\nwords=iphone\nmodel=icons/devices/iphone.glb\nyaw=180\n");
        ASSERT_TRUE(turned);
        EXPECT_NEAR(turned->yaw, Pi, 1e-5f);
        EXPECT_FLOAT_EQ(ParseDeviceIcon("id=iphone\nwords=iphone\nmodel=icons/devices/iphone.glb\nyaw=nope\n")->yaw, 0);
        const auto phone = ParseDeviceIcon("# a fallback\nid=phone\nkind=Phone\nmodel=icons/devices/nokia.glb\n");
        ASSERT_TRUE(phone);
        EXPECT_EQ(phone->kind, "phone");
        EXPECT_TRUE(phone->words.empty());
        EXPECT_FALSE(ParseDeviceIcon("id=nope\nmodel=icons/devices/nokia.glb\n"));
        EXPECT_FALSE(ParseDeviceIcon("words=iphone\nmodel=icons/devices/iphone.glb\n"));
    }

    TEST(DeviceIcons, ANamedDeviceWinsAndAnotherPhoneFallsBack)
    {
        const std::vector<DeviceIconRule> rules{
            *ParseDeviceIcon("id=nest\nwords=nest\nmodel=nest.glb\n"),
            *ParseDeviceIcon("id=iphone\nwords=iphone\nmodel=iphone.glb\n"),
            *ParseDeviceIcon("id=phone\nkind=phone\nmodel=nokia.glb\n"),
            *ParseDeviceIcon("id=tv\nkind=tv\nmodel=tv.glb\n"),
        };
        EXPECT_EQ(IconForDevice(rules, Named("Yuris-iPhone", "Apple"))->id, "iphone");
        EXPECT_EQ(IconForDevice(rules, Named("Pixel-7-Pro", "private address"))->id, "phone");
        EXPECT_EQ(IconForDevice(rules, Named("android-d3ad431725891600", "private address"))->id, "phone");
        EXPECT_EQ(IconForDevice(rules, Named("Galaxy-S24"))->id, "phone");
        NetworkDevice nest = Named("Kitchen", "Google, Inc.");
        nest.model = "Google Nest Mini";
        EXPECT_EQ(IconForDevice(rules, nest)->id, "nest");
        nest.model.clear();
        nest.label = "Nest";
        EXPECT_EQ(IconForDevice(rules, nest)->id, "nest");
        EXPECT_EQ(IconForDevice(rules, Named("Chromecast", "Google, Inc.")), nullptr);
        EXPECT_EQ(IconForDevice(rules, Named("BRAVIA", "Sony Corporation"))->id, "tv");
        EXPECT_EQ(IconForDevice(rules, Named("fedora", "FUJITSU LIMITED")), nullptr);
    }
}
