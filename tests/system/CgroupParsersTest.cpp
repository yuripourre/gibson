#include "CgroupParsers.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(AppName, NamesTheAppInAUnit)
    {
        EXPECT_EQ(AppName("app-gnome-org.gnome.Software-3110.scope"), "Software");
        EXPECT_EQ(AppName("app-flatpak-org.mozilla.firefox-12.scope"), "firefox");
        EXPECT_EQ(AppName("app-gnome-firefox-4242.scope"), "firefox");
        EXPECT_EQ(AppName("app-org.gnome.Terminal.slice"), "Terminal");
        EXPECT_EQ(AppName("app-gnome\\x2dsession\\x2dmanager.slice"), "gnome-session-manager");
        EXPECT_EQ(AppName("app-gnome-org.gnome.Evolution\\x2dalarm\\x2dnotify-3101.scope"), "Evolution-alarm-notify");
        EXPECT_EQ(AppName("dbus-:1.2-org.gnome.Shell.CalendarServer@0.service"), "Shell.CalendarServer");
        EXPECT_EQ(AppName("org.gnome.Shell@wayland.service"), "Shell");
        EXPECT_EQ(AppName("pipewire.service"), "pipewire");
        // Only scopes end in a pid.
        EXPECT_EQ(AppName("localsearch-3.service"), "localsearch-3");
    }

    TEST(AppDesktopId, KeepsTheWholeIdOfLaunchedApps)
    {
        EXPECT_EQ(AppDesktopId("app-gnome-org.gnome.Software-3110.scope"), "org.gnome.Software");
        EXPECT_EQ(AppDesktopId("app-flatpak-org.mozilla.firefox-12.scope"), "org.mozilla.firefox");
        EXPECT_EQ(AppDesktopId("app-gnome-firefox-4242.scope"), "firefox");
        EXPECT_EQ(AppDesktopId("app-org.gnome.Terminal.slice"), "org.gnome.Terminal");
        EXPECT_EQ(AppDesktopId("app-gnome-org.gnome.Evolution\\x2dalarm\\x2dnotify-3101.scope"), "org.gnome.Evolution-alarm-notify");
        // Services have no window to bring forward.
        EXPECT_EQ(AppDesktopId("dbus-:1.2-org.gnome.Shell.CalendarServer@0.service"), "");
        EXPECT_EQ(AppDesktopId("pipewire.service"), "");
        EXPECT_EQ(AppDesktopId("org.gnome.Shell@wayland.service"), "");
    }

    TEST(ParentAppUnit, FindsTheUnitUnderAppOrSessionSlice)
    {
        EXPECT_EQ(ParentAppUnit("/user.slice/user-1000.slice/user@1000.service/app.slice/app-claude-1.scope"), "app-claude-1.scope");
        EXPECT_EQ(ParentAppUnit("/user.slice/user-1000.slice/user@1000.service/session.slice/app-org.gnome.Terminal.slice/vte-spawn-1.scope"),
            "app-org.gnome.Terminal.slice");
        EXPECT_TRUE(ParentAppUnit("/system.slice/docker-abc.scope").empty());
    }

    TEST(ContainerScope, FindsDockerAndPodman)
    {
        EXPECT_EQ(ContainerScope("docker-0123abcd.scope"), (std::pair<std::string, std::string>{"docker", "0123abcd"}));
        EXPECT_EQ(ContainerScope("libpod-89ef.scope"), (std::pair<std::string, std::string>{"podman", "89ef"}));
        EXPECT_FALSE(ContainerScope("libpod-conmon-89ef.scope"));
        EXPECT_FALSE(ContainerScope("docker.service"));
        EXPECT_FALSE(ContainerScope("app-gnome-firefox-12.scope"));
    }

    TEST(DockerNames, ReadsIdNameAndImage)
    {
        const char* json = R"([{"Id":"aaa","Names":["/web"],"Image":"nginx:1.27","ImageID":"sha256:1","NetworkSettings":{"Networks":)"
                           R"({"bridge":{"NetworkID":"n1","EndpointID":"e1"}}}},{"Id":"bbb","Names":["/db"],"Image":"postgres"}])";
        const auto names = DockerNames(json);
        ASSERT_EQ(names.size(), 2u);
        EXPECT_EQ(names[0].id, "aaa");
        EXPECT_EQ(names[0].name, "web");
        EXPECT_EQ(names[0].image, "nginx:1.27");
        EXPECT_EQ(names[1].name, "db");
        EXPECT_TRUE(DockerNames("").empty());
    }

    TEST(PodmanNames, ReadsTheImageNameFromItsMetadata)
    {
        const char* json = R"([{"id":"ccc","names":["probe"],"image":"9f2e","metadata":"{\"image-name\":\"docker.io/library/alpine:latest\"}"},)"
                           R"({"id":"ddd","names":["bare"],"image":"77aa"}])";
        const auto names = PodmanNames(json);
        ASSERT_EQ(names.size(), 2u);
        EXPECT_EQ(names[0].name, "probe");
        EXPECT_EQ(names[0].image, "docker.io/library/alpine:latest");
        EXPECT_EQ(names[1].id, "ddd");
        EXPECT_EQ(names[1].image, "");
    }
}
