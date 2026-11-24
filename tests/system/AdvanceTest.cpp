#include "Advance.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(Advance, CopiesEveryGpusVramFromTheLaterSample)
    {
        SystemSample before, after;
        after.gpus = {{"Test GPU", 4e9, 16e9}, {"Integrated", 3e9, 2e9}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.gpus.size(), 2u);
        EXPECT_EQ(s.gpus[0], (VideoMemory{"Test GPU", 4e9, 16e9}));
        // Never more used than there is.
        EXPECT_DOUBLE_EQ(s.gpus[1].used, 2e9);
    }

    TEST(Advance, ComputesLevelsFromTheLaterSample)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        after.memTotal = 100;
        after.memAvailable = 30;
        after.swapTotal = 50;
        after.swapFree = 60;
        const SystemSnapshot s = Advance(before, after);
        EXPECT_DOUBLE_EQ(s.memUsed, 70);
        // More free than total never makes negative use.
        EXPECT_DOUBLE_EQ(s.swapUsed, 0);
    }

    TEST(Advance, ComputesRatesOverTheTimeBetween)
    {
        SystemSample before, after;
        before.time = 0;
        after.time = 2'000'000;
        before.rx = 1000;
        after.rx = 5000;
        before.tx = 100;
        after.tx = 50;
        before.activeOpens = 10;
        after.activeOpens = 13;
        before.cpu = {{100, 1000}, {50, 500}};
        after.cpu = {{350, 2000}, {50, 1000}};
        before.sectors["sda1"] = 10;
        after.sectors["sda1"] = 20;
        after.mounts = {{"/", "sda1", 1000, 400}, {"/media/usb", "sdb1", 10, 5}};
        const SystemSnapshot s = Advance(before, after);
        EXPECT_DOUBLE_EQ(s.rxRate, 2000);
        // Counters that went backwards (an interface reset) count as nothing.
        EXPECT_DOUBLE_EQ(s.txRate, 0);
        EXPECT_EQ(s.activeOpens, 3);
        EXPECT_FLOAT_EQ(s.cpu, 0.25f);
        ASSERT_EQ(s.cores.size(), 1u);
        EXPECT_FLOAT_EQ(s.cores[0], 0);
        ASSERT_EQ(s.disks.size(), 2u);
        EXPECT_DOUBLE_EQ(s.disks[0].ioRate, 10 * 512.0 / 2);
        // A disk without an earlier reading has no rate yet.
        EXPECT_DOUBLE_EQ(s.disks[1].ioRate, 0);
    }

    TEST(Advance, AddsUpAppsAndTheirCpu)
    {
        SystemSample before, after;
        before.time = 0;
        after.time = 2'000'000;
        before.units = {{"app-gnome-firefox-1.scope", 1'000'000, 0, 0}, {"app-gnome-firefox-2.scope", 0, 0, 0}};
        after.units = {{"app-gnome-firefox-1.scope", 2'000'000, 100, 3}, {"app-gnome-firefox-2.scope", 1'000'000, 50, 2},
            {"pipewire.service", 9'000'000, 10, 1}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 2u);
        EXPECT_EQ(s.apps[0].name, "firefox");
        EXPECT_FLOAT_EQ(s.apps[0].cpu, 1);
        EXPECT_DOUBLE_EQ(s.apps[0].memory, 150);
        EXPECT_EQ(s.apps[0].processes, 5);
        // New since the last sample: no rate yet.
        EXPECT_EQ(s.apps[1].name, "pipewire");
        EXPECT_FLOAT_EQ(s.apps[1].cpu, 0);
    }

    TEST(Advance, TakesTheAppIdTheProbeGives)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        SystemSample::Unit firefox{"firefox", 0, 100, 1};
        firefox.desktopId = "firefox";
        firefox.iconFile = "C:\\Program Files\\Mozilla Firefox\\firefox.exe";
        after.units = {firefox, {"app-gnome-org.gnome.Nautilus-7.scope", 0, 10, 1}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 2u);
        const auto named = [&](const std::string& name) {
            return *std::find_if(s.apps.begin(), s.apps.end(), [&](const RunningApp& app) { return app.name == name; });
        };
        EXPECT_EQ(named("firefox").desktopId, "firefox");
        EXPECT_EQ(named("firefox").iconFile, "C:\\Program Files\\Mozilla Firefox\\firefox.exe");
        // Without one it still comes from the unit's name.
        EXPECT_EQ(named("Nautilus").desktopId, "org.gnome.Nautilus");
    }

    TEST(Advance, ReadsTroubleSinceTheLastSample)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        before.outSegs = 1000;
        after.outSegs = 2000;
        before.retransSegs = 10;
        after.retransSegs = 60;
        before.oomKills = 3;
        after.oomKills = 5;
        before.throttles = 7;
        after.throttles = 7;
        after.packageTemp = 81.5;
        after.cpuPressure = 12.5;
        after.exposed = {8123};
        after.listenerOwners[8123] = {"python3", {}};
        after.links = {{"wg0", true, true}, {"eth0", false, false}};
        before.linkFaults["wg0"] = {1, 2};
        after.linkFaults["wg0"] = {4, 2};
        const SystemSnapshot s = Advance(before, after);
        EXPECT_FLOAT_EQ(s.retransmit, 0.05f);
        EXPECT_EQ(s.oomKills, 2);
        EXPECT_FALSE(s.throttling);
        EXPECT_DOUBLE_EQ(s.packageTemp, 81.5);
        EXPECT_DOUBLE_EQ(s.cpuPressure, 12.5);
        EXPECT_EQ(s.exposed, (std::vector<int>{8123}));
        EXPECT_EQ(s.listenerOwners.at(8123).process, "python3");
        ASSERT_EQ(s.links.size(), 2u);
        EXPECT_TRUE(s.links[0].vpn);
        EXPECT_EQ(s.links[0].errors, 3u);
        EXPECT_EQ(s.links[0].drops, 0u);
        // No counters from before: nothing to count.
        EXPECT_EQ(s.links[1].errors, 0u);
        after.throttles = 8;
        EXPECT_TRUE(Advance(before, after).throttling);
    }

    TEST(Advance, ContainersGetTheirCpu)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        before.containers = {{"abc", "docker", "web", "nginx", 1'000'000, 0, 1}};
        after.containers = {{"abc", "docker", "web", "nginx", 1'500'000, 64e6, 3}, {"def", "podman", "db", "", 9'000'000, 1e6, 1}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.containers.size(), 2u);
        EXPECT_EQ(s.containers[0].name, "web");
        EXPECT_EQ(s.containers[0].image, "nginx");
        EXPECT_FLOAT_EQ(s.containers[0].cpu, 0.5f);
        EXPECT_DOUBLE_EQ(s.containers[0].memory, 64e6);
        EXPECT_EQ(s.containers[0].processes, 3);
        EXPECT_FLOAT_EQ(s.containers[1].cpu, 0);
    }

    TEST(Advance, AppsKnowTheirDesktopId)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        after.units = {{"app-gnome-org.gnome.Software-3110.scope", 0, 10, 1}, {"pipewire.service", 0, 10, 1}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 2u);
        EXPECT_EQ(s.apps[0].name, "Software");
        EXPECT_EQ(s.apps[0].desktopId, "org.gnome.Software");
        EXPECT_EQ(s.apps[1].desktopId, "");
    }

    TEST(Advance, ATerminalKeepsOneForegroundCommand)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        after.units = {{"app-org.gnome.Terminal.slice", 0, 10, 2, "claude", ""}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 1u);
        EXPECT_EQ(s.apps[0].name, "Terminal");
        EXPECT_EQ(s.apps[0].foreground, "claude");
        EXPECT_EQ(s.apps[0].desktopId, "org.gnome.Terminal");
    }

    TEST(Advance, MixedForegroundCommandsCancel)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        after.units = {{"app-org.gnome.Terminal.slice", 0, 10, 1, "claude", ""}, {"app-gnome-org.gnome.Terminal-9.scope", 0, 5, 1, "vim", ""}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 1u);
        EXPECT_TRUE(s.apps[0].foreground.empty());
    }

    TEST(Advance, AnAppKeepsAnIconFoundBesideIt)
    {
        SystemSample before, after;
        after.time = 1'000'000;
        after.units = {{"app-cursor-5.scope", 0, 10, 4, "", "/tmp/cursor.png"}};
        const SystemSnapshot s = Advance(before, after);
        ASSERT_EQ(s.apps.size(), 1u);
        EXPECT_EQ(s.apps[0].name, "cursor");
        EXPECT_EQ(s.apps[0].iconFile, "/tmp/cursor.png");
    }

    TEST(Advance, NeverDividesByATinyInterval)
    {
        SystemSample before, after;
        before.rx = 0;
        after.rx = 1000;
        // Same timestamp: treated as 50 ms.
        EXPECT_DOUBLE_EQ(Advance(before, after).rxRate, 1000 / 0.05);
    }
}

namespace Gibson
{
    TEST(Advance, RunsTheStepsItIsGivenInOrder)
    {
        SystemSample before, after;
        before.time = 0;
        after.time = 2'000'000;
        const std::vector<AdvanceStep> steps{
            [](const AdvanceInput& in, SystemSnapshot& s) { s.rxRate = in.seconds; },
            [](const AdvanceInput&, SystemSnapshot& s) { s.txRate = s.rxRate * 2; },
        };
        const SystemSnapshot snapshot = Advance(before, after, steps);
        EXPECT_DOUBLE_EQ(snapshot.rxRate, 2.0);
        EXPECT_DOUBLE_EQ(snapshot.txRate, 4.0);
        // Nothing else is filled in without its step.
        EXPECT_EQ(snapshot.memTotal, 0);
    }

    TEST(Advance, TheBuiltinStepsCoverEveryConcern)
    {
        // Memory, CPU, network, disks, apps, containers, services, video.
        EXPECT_EQ(BuiltinAdvanceSteps().size(), 8u);
    }
}
