#include "Config.h"

#include "TempDir.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        Config Defaults()
        {
            Config config;
            config.root = "/home/someone/Desktop";
            config.world = "/home/someone/.config/gibson/world.ini";
            config.terminal = "ptyxis --";
            return config;
        }
    }

    TEST(Config, KeepsDefaultsWithoutAFile)
    {
        const Config config = Config::Parse("", Defaults(), "/home/someone");
        EXPECT_EQ(config.root, "/home/someone/Desktop");
        EXPECT_EQ(config.terminal, "ptyxis --");
        EXPECT_FALSE(config.showHidden);
        EXPECT_EQ(config.maxItems, 2000);
        EXPECT_TRUE(config.telemetry);
    }

    TEST(Config, ReadsEverySetting)
    {
        TestSupport::TempDir home;
        home.MakeFolder("Downloads");
        const Config config = Config::Parse("[gibson]\n"
                                            "root=~/Downloads\n"
                                            "show-hidden=true\n"
                                            "max-items=50\n"
                                            "telemetry=false\n"
                                            "terminal=kgx --\n"
                                            "world=~/worlds/main.ini\n",
            Defaults(), home.Path());
        EXPECT_EQ(config.root, home / "Downloads");
        EXPECT_TRUE(config.showHidden);
        EXPECT_EQ(config.maxItems, 50);
        EXPECT_FALSE(config.telemetry);
        EXPECT_EQ(config.terminal, "kgx --");
        EXPECT_EQ(config.world, home / "worlds/main.ini");
    }

    TEST(Config, IgnoresBadValues)
    {
        const Config config = Config::Parse("[gibson]\n"
                                            "root=/does/not/exist\n"
                                            "show-hidden=perhaps\n"
                                            "max-items=-4\n"
                                            "terminal=\n",
            Defaults(), "/home/someone");
        EXPECT_EQ(config.root, "/home/someone/Desktop");
        EXPECT_FALSE(config.showHidden);
        EXPECT_EQ(config.maxItems, 2000);
        EXPECT_EQ(config.terminal, "ptyxis --");
    }

    TEST(Config, IgnoresAFileThatIsNotAKeyFile)
    {
        EXPECT_EQ(Config::Parse("this is [not valid", Defaults(), "/h").terminal, "ptyxis --");
    }
}
