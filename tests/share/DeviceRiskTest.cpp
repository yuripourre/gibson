#include "DeviceRisk.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        NetworkDevice Device(const std::string& name, const std::string& vendor, bool router = false)
        {
            return {"192.168.50.9", "cc:f4:11:9a:09:a1", name, vendor, "wlan0", router, 0};
        }
    }

    TEST(DeviceRisk, KindsComeFromTheNameAndTheMaker)
    {
        EXPECT_EQ(KindOfDevice(Device("Google-Nest-Mini", "Google, Inc.")), DeviceKind::Speaker);
        EXPECT_EQ(KindOfDevice(Device("", "Google, Inc.")), DeviceKind::Speaker);
        EXPECT_EQ(KindOfDevice(Device("Android-2", "Sony Corporation")), DeviceKind::Tv);
        EXPECT_EQ(KindOfDevice(Device("BRAVIA-XR", "private address")), DeviceKind::Tv);
        EXPECT_EQ(KindOfDevice(Device("android-d3ad431725891600", "private address")), DeviceKind::Phone);
        EXPECT_EQ(KindOfDevice(Device("Pixel-7-Pro", "private address")), DeviceKind::Phone);
        EXPECT_EQ(KindOfDevice(Device("fedora-2", "FUJITSU LIMITED")), DeviceKind::Computer);
        EXPECT_EQ(KindOfDevice(Device("", "ASUSTek COMPUTER INC.", true)), DeviceKind::Router);
        EXPECT_EQ(KindOfDevice(Device("", "")), DeviceKind::Unknown);
    }

    TEST(DeviceRisk, AdbOnATvIsARedFlagAndCastPortsAreNot)
    {
        const DeviceAssessment tv = AssessPorts(DeviceKind::Tv, {5555, 8008, 8009, 52323});
        EXPECT_TRUE(tv.red);
        ASSERT_EQ(tv.findings.size(), 4u);
        // Red flags first.
        EXPECT_EQ(tv.findings[0].port, 5555);
        EXPECT_EQ(tv.findings[0].verdict, PortVerdict::RedFlag);
        EXPECT_NE(tv.findings[0].why.find("taken over"), std::string::npos);
        EXPECT_EQ(tv.warning, "Open: ADB (Android debugging) (5555)");
        EXPECT_TRUE(std::all_of(tv.findings.begin() + 1, tv.findings.end(), [](const PortFinding& f) { return f.verdict == PortVerdict::Expected; }));

        // The Nest as it answered: casting, setup and 9000, all expected.
        const DeviceAssessment nest = AssessPorts(DeviceKind::Speaker, {8008, 8009, 8443, 9000, 10001});
        EXPECT_FALSE(nest.red);
        EXPECT_TRUE(nest.warning.empty());
        EXPECT_TRUE(std::all_of(nest.findings.begin(), nest.findings.end(), [](const PortFinding& f) { return f.verdict == PortVerdict::Expected; }));
    }

    TEST(DeviceRisk, WhatIsRedDependsOnWhatTheDeviceIs)
    {
        // SSH is a computer's own business, but no speaker's.
        EXPECT_FALSE(AssessPorts(DeviceKind::Computer, {22}).red);
        EXPECT_TRUE(AssessPorts(DeviceKind::Speaker, {22}).red);
        // Telnet and proxies are red on anything.
        EXPECT_TRUE(AssessPorts(DeviceKind::Computer, {23}).red);
        EXPECT_TRUE(AssessPorts(DeviceKind::Router, {1080}).red);
        // Databases and engine APIs are tried, and stay "worth a look" until an
        // audit check confirms them. SMB on a computer is expected.
        EXPECT_EQ(AssessPorts(DeviceKind::Computer, {6379}).findings[0].verdict, PortVerdict::WorthALook);
        EXPECT_EQ(AssessPorts(DeviceKind::Computer, {445}).findings[0].verdict, PortVerdict::Expected);
        // A port with no known meaning is worth a look, not red.
        const DeviceAssessment odd = AssessPorts(DeviceKind::Tv, {12345});
        EXPECT_FALSE(odd.red);
        ASSERT_EQ(odd.findings.size(), 1u);
        EXPECT_EQ(odd.findings[0].verdict, PortVerdict::WorthALook);
        EXPECT_EQ(odd.findings[0].service, "port 12345");
    }

    TEST(DeviceRisk, TheReportSaysWhatToDoAndWhatItCannotSee)
    {
        const NetworkDevice tv = Device("Android-2", "Sony Corporation");
        const std::string red = DeviceReport(tv, AssessPorts(DeviceKind::Tv, {5555}));
        EXPECT_NE(red.find("RED FLAG: ADB"), std::string::npos);
        EXPECT_NE(red.find("factory settings"), std::string::npos);
        EXPECT_NE(red.find("does not mean it is clean"), std::string::npos);
        const std::string quiet = DeviceReport(tv, AssessPorts(DeviceKind::Tv, {}));
        EXPECT_NE(quiet.find("None of the"), std::string::npos);
        EXPECT_NE(quiet.find("does not mean it is clean"), std::string::npos);
        EXPECT_EQ(quiet.find("factory settings"), std::string::npos);
        // ADB, telnet and the Cast ports are among those tried.
        for (const uint16_t port : {5555, 23, 8008, 22, 1883, 2375, 6379, 9200, 11211, 27017})
        {
            EXPECT_NE(std::find(CheckedPorts().begin(), CheckedPorts().end(), port), CheckedPorts().end()) << port;
        }
    }
}
