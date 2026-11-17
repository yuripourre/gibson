#include "Advance.h"
#include "probes/ServiceProbe.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(MergeServices, KeepsYoursAndDockerAndDropsTheOs)
    {
        const std::vector<UnitFileRecord> files{
            {"/usr/lib/systemd/system/docker.service", "disabled"},
            {"/usr/lib/systemd/system/sshd.service", "disabled"},
            {"/usr/lib/systemd/system/NetworkManager.service", "enabled"},
            {"/etc/systemd/system/ollama.service", "disabled"},
            {"/usr/local/lib/systemd/system/lab.service", "static"},
            {"/usr/lib/systemd/system/bluetooth.service", "enabled-runtime"},
            {"/lib/systemd/system/systemd-logind.service", "static"},
            {"/usr/lib/systemd/system/cups.socket", "enabled"},
        };
        const std::vector<LoadedUnitRecord> loaded{
            {"docker.service", "Docker Application Container Engine", "inactive", "dead"},
            {"NetworkManager.service", "Network Manager", "active", "running"},
            {"cron.service", "Regular background program processing daemon", "failed", "failed"},
        };
        const std::vector<SystemService> services = MergeServices(files, loaded);
        // Active first, then the rest by name. The socket, the disabled OS unit,
        // the static OS unit, and the loaded unit with no file are left out.
        ASSERT_EQ(services.size(), 5u);
        EXPECT_EQ(services[0].name, "NetworkManager");
        EXPECT_EQ(services[0].description, "Network Manager");
        EXPECT_EQ(services[0].active, "active");
        EXPECT_EQ(services[0].sub, "running");
        EXPECT_EQ(services[0].fileState, "enabled");
        EXPECT_EQ(services[1].name, "bluetooth");
        EXPECT_EQ(services[1].fileState, "enabled-runtime");
        EXPECT_EQ(services[2].name, "docker");
        EXPECT_EQ(services[2].description, "Docker Application Container Engine");
        EXPECT_EQ(services[2].active, "inactive");
        EXPECT_EQ(services[2].sub, "dead");
        EXPECT_EQ(services[2].fileState, "disabled");
        EXPECT_EQ(services[3].name, "lab");
        EXPECT_EQ(services[3].fileState, "static");
        EXPECT_EQ(services[4].name, "ollama");
        EXPECT_EQ(services[4].active, "inactive");
        EXPECT_EQ(services[4].fileState, "disabled");
    }

    TEST(MergeServices, AFileWithNothingLoadedIsInactive)
    {
        const std::vector<SystemService> services = MergeServices({{"bluetooth.service", "enabled"}}, {});
        ASSERT_EQ(services.size(), 1u);
        EXPECT_EQ(services[0].name, "bluetooth");
        EXPECT_EQ(services[0].active, "inactive");
        EXPECT_EQ(services[0].fileState, "enabled");
    }

    TEST(Advance, CopiesServicesFromTheLaterSample)
    {
        SystemSample before;
        SystemSample after;
        after.services = {{"docker", "Docker", "active", "running", "enabled"}};
        const SystemSnapshot snapshot = Advance(before, after);
        ASSERT_EQ(snapshot.services.size(), 1u);
        EXPECT_EQ(snapshot.services[0].name, "docker");
        EXPECT_EQ(snapshot.services[0].fileState, "enabled");
    }
}
