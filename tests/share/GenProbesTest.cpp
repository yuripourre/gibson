#include "GenProbes.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <glib.h>
#include <glib/gstdio.h>

namespace Gibson
{
#ifndef _WIN32
    TEST(GenProbes, BlenderIsOfferedOnceInstalledAndNotAfter)
    {
        using namespace std::chrono_literals;
        TestSupport::TempDir home;
        // Looks again at every question, and waits for each look.
        GenProbeSettings settings;
        settings.userBin = home / "bin";
        settings.maxAge = 0ms;
        settings.wait = 10s;
        // Only the scratch bin: this computer's own Blender would be found first.
        const std::string path = g_getenv("PATH");
        g_setenv("PATH", (home / "none").c_str(), TRUE);
        GenCapabilities written{{"written", "by hand"}};
        const auto offered = ProbedGenCapabilities([&] { return written; }, settings);
        EXPECT_EQ(offered(), written);
        home.MakeFolder("bin");
        home.MakeFile("bin/blender", "#!/bin/sh\necho 'Blender 9.9'\necho more\n");
        g_chmod((home / "bin/blender").c_str(), 0700);
        EXPECT_EQ(offered().at("blender"), "Blender 9.9, headless (" + (home / "bin/blender") + ")");
        // gibson.conf wins.
        written["blender"] = "mine";
        EXPECT_EQ(offered().at("blender"), "mine");
        written.erase("blender");
        g_unlink((home / "bin/blender").c_str());
        EXPECT_EQ(offered(), written);
        g_setenv("PATH", path.c_str(), TRUE);
    }
#endif
}
