#include "Config.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <unistd.h>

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
        // Nobody may run commands here until it is turned on.
        EXPECT_FALSE(config.remoteCommands);
        // A new Gibson from a paired computer is asked about by default.
        EXPECT_EQ(config.updates, "ask");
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

    TEST(Config, RemembersWhetherWindowPreviewsShow)
    {
        const std::string data = "# my settings\n[gibson]\nmax-items=50\n\n[icons]\nclaude=~/c.svg\n";
        const auto off = Config::WithWindowPreviews(data, false);
        ASSERT_TRUE(off);
        const Config config = Config::Parse(*off, Defaults(), "/home/someone");
        EXPECT_FALSE(config.windowPreviews);
        // The rest stays as it was.
        EXPECT_EQ(config.maxItems, 50);
        EXPECT_EQ(config.icons.count("claude"), 1u);
        EXPECT_NE(off->find("# my settings"), std::string::npos);
        // Turned on again, in place.
        const auto on = Config::WithWindowPreviews(*off, true);
        ASSERT_TRUE(on);
        EXPECT_TRUE(Config::Parse(*on, Defaults(), "/home/someone").windowPreviews);
    }

    TEST(Config, SavesWindowPreviewsWithoutAFileYet)
    {
        const auto text = Config::WithWindowPreviews("", false);
        ASSERT_TRUE(text);
        EXPECT_FALSE(Config::Parse(*text, Defaults(), "/home/someone").windowPreviews);
    }

    TEST(Config, RemembersWhetherBrowserTerminalsAreOn)
    {
        EXPECT_FALSE(Config::Parse("", Defaults(), "/home/someone").webTerminals);
        const auto on = Config::WithWebTerminals("[gibson]\nwindow-previews=false\n", true);
        ASSERT_TRUE(on);
        const Config config = Config::Parse(*on, Defaults(), "/home/someone");
        EXPECT_TRUE(config.webTerminals);
        EXPECT_FALSE(config.windowPreviews);
        EXPECT_FALSE(Config::Parse(*Config::WithWebTerminals(*on, false), Defaults(), "/home/someone").webTerminals);
        EXPECT_EQ(Config::Parse("[gibson]\nweb-port=99999\n", Defaults(), "/h").webPort, 47616);
        EXPECT_EQ(Config::Parse("[gibson]\nweb-port=8080\n", Defaults(), "/h").webPort, 8080);
    }

    TEST(Config, TheSshPortIsWhereSshListensNotAGibsonPort)
    {
        EXPECT_EQ(Config::Parse("[gibson]\n", Defaults(), "/h").sshPort, 22);
        EXPECT_EQ(Config::Parse("[gibson]\nssh-port=2222\n", Defaults(), "/h").sshPort, 2222);
        EXPECT_EQ(Config::Parse("[gibson]\nssh-port=0\n", Defaults(), "/h").sshPort, 22);
        EXPECT_EQ(Config::Parse("[gibson]\nssh-port=70000\n", Defaults(), "/h").sshPort, 22);
    }

    TEST(Config, RemembersWhetherRemoteCommandsAreAllowed)
    {
        const auto on = Config::WithRemoteCommands("[gibson]\nfigures-roam=false\n", true);
        ASSERT_TRUE(on);
        const Config config = Config::Parse(*on, Defaults(), "/h");
        EXPECT_TRUE(config.remoteCommands);
        EXPECT_FALSE(config.figuresRoam);
        EXPECT_FALSE(Config::Parse(*Config::WithRemoteCommands(*on, false), Defaults(), "/h").remoteCommands);
    }

    TEST(Config, HostsAreAListOfAddresses)
    {
        EXPECT_TRUE(Config::Parse("", Defaults(), "/h").hosts.empty());
        EXPECT_EQ(Config::Parse("[gibson]\nhosts=203.0.113.7, gpu.example.com:41800;  203.0.113.7\n", Defaults(), "/h").hosts,
            (std::vector<std::string>{"203.0.113.7", "gpu.example.com:41800"}));
    }

    TEST(Config, RemembersTheHostsAndKeepsTheRest)
    {
        const auto two = Config::WithHosts("# mine\n[gibson]\nremote-commands=true\n", {"203.0.113.7", "vps:41800"});
        ASSERT_TRUE(two);
        const Config config = Config::Parse(*two, Defaults(), "/h");
        EXPECT_EQ(config.hosts, (std::vector<std::string>{"203.0.113.7", "vps:41800"}));
        EXPECT_TRUE(config.remoteCommands);
        EXPECT_NE(two->find("# mine"), std::string::npos);
        const auto none = Config::WithHosts(*two, {});
        ASSERT_TRUE(none);
        EXPECT_EQ(none->find("hosts"), std::string::npos);
        EXPECT_FALSE(Config::WithHosts("not a key file [", {"a"}));
    }

    TEST(Config, LowPowerQuietsTheSceneUnlessAskedOtherwise)
    {
        EXPECT_FALSE(Config::Parse("", Defaults(), "/h").lowPower);
        const Config quiet = Config::Parse("[gibson]\nlow-power=true\n", Defaults(), "/h");
        EXPECT_TRUE(quiet.lowPower);
        EXPECT_FALSE(quiet.figuresRoam);
        EXPECT_FALSE(quiet.windowPreviews);
        const Config asked = Config::Parse("[gibson]\nlow-power=true\nfigures-roam=true\nwindow-previews=true\n", Defaults(), "/h");
        EXPECT_TRUE(asked.figuresRoam);
        EXPECT_TRUE(asked.windowPreviews);
    }

    TEST(Config, RemembersLowPower)
    {
        const auto on = Config::WithLowPower("[gibson]\nsharing=true\n", true);
        ASSERT_TRUE(on);
        EXPECT_TRUE(Config::Parse(*on, Defaults(), "/h").lowPower);
        EXPECT_FALSE(Config::Parse(*Config::WithLowPower(*on, false), Defaults(), "/h").lowPower);
    }

    TEST(Config, RemembersHeadlessOnly)
    {
        EXPECT_FALSE(Config::Parse("", Defaults(), "/h").headlessOnly);
        const auto on = Config::WithHeadlessOnly("[gibson]\nsharing=true\n", true);
        ASSERT_TRUE(on);
        const Config config = Config::Parse(*on, Defaults(), "/h");
        EXPECT_TRUE(config.headlessOnly);
        EXPECT_TRUE(config.sharing);
        const auto off = Config::WithHeadlessOnly(*on, false);
        ASSERT_TRUE(off);
        EXPECT_FALSE(Config::Parse(*off, Defaults(), "/h").headlessOnly);
        EXPECT_TRUE(Config::Parse(*off, Defaults(), "/h").sharing);
    }

    TEST(Config, RemembersWhetherFiguresRoam)
    {
        EXPECT_TRUE(Config::Parse("", Defaults(), "/home/someone").figuresRoam);
        const auto off = Config::WithFiguresRoam("[gibson]\nmax-items=50\n", false);
        ASSERT_TRUE(off);
        const Config config = Config::Parse(*off, Defaults(), "/home/someone");
        EXPECT_FALSE(config.figuresRoam);
        EXPECT_EQ(config.maxItems, 50);
        EXPECT_TRUE(Config::Parse(*Config::WithFiguresRoam(*off, true), Defaults(), "/home/someone").figuresRoam);
    }

    TEST(Config, LeavesABrokenFileAlone)
    {
        EXPECT_FALSE(Config::WithWindowPreviews("this is not a key file\n", false));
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

    TEST(Config, ReadsIconPaths)
    {
        const Config config = Config::Parse("[icons]\n"
                                            "claude=~/icons/claude.png\n"
                                            "cursor=/tmp/cursor.png\n"
                                            "blank=\n",
            Defaults(), "/home/someone");
        EXPECT_EQ(config.icons.at("claude"), "/home/someone/icons/claude.png");
        EXPECT_EQ(config.icons.at("cursor"), "/tmp/cursor.png");
        EXPECT_EQ(config.icons.count("blank"), 0u);
    }

    TEST(Config, TheNetworkScansStayOffUntilAsked)
    {
        const Config fresh = Config::Parse("", Defaults(), "/h");
        EXPECT_FALSE(fresh.scanDevices);
        EXPECT_FALSE(fresh.scanWifi);
        const auto devices = Config::WithScanDevices("[gibson]\nstocks=true\n", true);
        ASSERT_TRUE(devices);
        const Config one = Config::Parse(*devices, Defaults(), "/h");
        EXPECT_TRUE(one.scanDevices);
        EXPECT_FALSE(one.scanWifi);
        EXPECT_TRUE(one.stocks);
        const auto both = Config::WithScanWifi(*devices, true);
        ASSERT_TRUE(both);
        EXPECT_TRUE(Config::Parse(*both, Defaults(), "/h").scanWifi);
        EXPECT_FALSE(Config::Parse(*Config::WithScanDevices(*both, false), Defaults(), "/h").scanDevices);
        EXPECT_FALSE(Config::Parse("[gibson]\nscan-wifi=maybe\n", Defaults(), "/h").scanWifi);
    }

    TEST(Config, StocksStayOffUntilAsked)
    {
        EXPECT_FALSE(Config::Parse("", Defaults(), "/h").stocks);
        EXPECT_FALSE(Config::Parse("[gibson]\nstocks=sure\n", Defaults(), "/h").stocks);
        const auto on = Config::WithStocks("[gibson]\nfigures-roam=false\n", true);
        ASSERT_TRUE(on);
        const Config config = Config::Parse(*on, Defaults(), "/h");
        EXPECT_TRUE(config.stocks);
        EXPECT_FALSE(config.figuresRoam);
        EXPECT_FALSE(Config::Parse(*Config::WithStocks(*on, false), Defaults(), "/h").stocks);
        const Config fresh = Config::Parse("", Defaults(), "/h");
        EXPECT_EQ(fresh.stockSpan, "1d");
        EXPECT_EQ(fresh.stockPace, "1h");
        EXPECT_EQ(Config::Parse("[gibson]\nstocks-range=nope\nstocks-pace=2h\n", Defaults(), "/h").stockSpan, "1d");
        EXPECT_EQ(Config::Parse("[gibson]\nstocks-pace=2h\n", Defaults(), "/h").stockPace, "1h");
        const auto span = Config::WithStockSpan("[gibson]\nstocks=false\n", "7d");
        ASSERT_TRUE(span);
        EXPECT_EQ(Config::Parse(*span, Defaults(), "/h").stockSpan, "7d");
        EXPECT_FALSE(Config::Parse(*span, Defaults(), "/h").stocks);
        const auto pace = Config::WithStockPace(*span, "5s");
        ASSERT_TRUE(pace);
        EXPECT_EQ(Config::Parse(*pace, Defaults(), "/h").stockPace, "5s");
        EXPECT_EQ(Config::Parse(*pace, Defaults(), "/h").stockSpan, "7d");
    }

    TEST(Config, ReadsAndSavesTheCpuModel)
    {
        EXPECT_TRUE(Config::Parse("[gibson]\n", Defaults(), "/h").cpuModel.empty());
        EXPECT_EQ(Config::Parse("[gibson]\ncpu-model=~/models/robot.glb\n", Defaults(), "/h").cpuModel, "/h/models/robot.glb");
        const std::string key(64, 'a');
        EXPECT_EQ(Config::Parse("[gibson]\ncpu-model=" + key + "\n", Defaults(), "/h").cpuModel, key);
        EXPECT_TRUE(Config::Parse("[gibson]\ncpu-model=\n", Defaults(), "/h").cpuModel.empty());
        const auto saved = Config::WithCpuModel("# mine\n[gibson]\nstocks=false\n", key);
        ASSERT_TRUE(saved);
        EXPECT_NE(saved->find("# mine"), std::string::npos);
        EXPECT_EQ(Config::Parse(*saved, Defaults(), "/h").cpuModel, key);
        const auto cleared = Config::WithCpuModel(*saved, "");
        ASSERT_TRUE(cleared);
        EXPECT_TRUE(Config::Parse(*cleared, Defaults(), "/h").cpuModel.empty());
    }

    TEST(Config, RemoteCommandsAreOnlyOnWhenAsked)
    {
        EXPECT_TRUE(Config::Parse("[gibson]\nremote-commands=true\n", Defaults(), "/h").remoteCommands);
        EXPECT_FALSE(Config::Parse("[gibson]\nremote-commands=false\n", Defaults(), "/h").remoteCommands);
        EXPECT_FALSE(Config::Parse("[gibson]\nremote-commands=sure\n", Defaults(), "/h").remoteCommands);
    }

    TEST(Config, UpdatePolicyTakesAskAutoOrOffAndIgnoresAnythingElse)
    {
        EXPECT_EQ(Config::Parse("[gibson]\nupdates=auto\n", Defaults(), "/home/someone").updates, "auto");
        EXPECT_EQ(Config::Parse("[gibson]\nupdates=off\n", Defaults(), "/home/someone").updates, "off");
        EXPECT_EQ(Config::Parse("[gibson]\nupdates=always\n", Defaults(), "/home/someone").updates, "ask");
    }

    TEST(Config, GeneratingIsOffWithNoWorkerUntilSet)
    {
        const Config none = Config::Parse("", Defaults(), "/h");
        EXPECT_FALSE(none.generate);
        EXPECT_TRUE(none.genCommand.empty());
        EXPECT_EQ(none.genTimeout, 3600);

        const Config set = Config::Parse("[gibson]\ngenerate=true\ngen-command=  tm worker --verbose \ngen-timeout=600\n", Defaults(), "/h");
        EXPECT_TRUE(set.generate);
        EXPECT_EQ(set.genCommand, "tm worker --verbose");
        EXPECT_EQ(set.genTimeout, 600);
    }

    TEST(Config, AnOddGenerateOrTimeoutKeepsTheDefault)
    {
        const Config config = Config::Parse("[gibson]\ngenerate=sure\ngen-timeout=0\n", Defaults(), "/h");
        EXPECT_FALSE(config.generate);
        EXPECT_EQ(config.genTimeout, 3600);
        EXPECT_EQ(Config::Parse("[gibson]\ngen-timeout=soon\n", Defaults(), "/h").genTimeout, 3600);
        EXPECT_EQ(Config::Parse("[gibson]\ngen-timeout=-5\n", Defaults(), "/h").genTimeout, 3600);
    }

    TEST(Config, OneJobAtATimeUntilTheOwnerSetsLimits)
    {
        const Config none = Config::Parse("", Defaults(), "/h");
        EXPECT_EQ(none.genJobs, 1);
        EXPECT_TRUE(none.genResources.empty());

        const Config set = Config::Parse("[gibson]\ngen-jobs=3\n[gen-resources]\ngpu = 1\nCPU=2\nnpu=0\n", Defaults(), "/h");
        EXPECT_EQ(set.genJobs, 3);
        EXPECT_EQ(set.genResources, (std::map<std::string, int>{{"cpu", 2}, {"gpu", 1}, {"npu", 0}}));
        // Odd values are left out; gen-jobs stays at least 1 and at most 64.
        const Config odd = Config::Parse("[gibson]\ngen-jobs=0\n[gen-resources]\ngpu=many\nbad/name=1\nram=-1\nvram-24g=2\n", Defaults(), "/h");
        EXPECT_EQ(odd.genJobs, 1);
        EXPECT_EQ(odd.genResources, (std::map<std::string, int>{{"vram-24g", 2}}));
        EXPECT_EQ(Config::Parse("[gibson]\ngen-jobs=500\n", Defaults(), "/h").genJobs, 64);
    }

    TEST(Config, CapabilitiesAreReadAgainWhenGibsonConfChanges)
    {
        using Capabilities = std::map<std::string, std::string>;
        TestSupport::TempDir home;
        const std::string path = home / "gibson.conf";
        const auto capabilities = Config::GenCapabilitiesReader(path);
        // No file yet: nothing offered.
        EXPECT_TRUE(capabilities().empty());
        home.MakeFile("gibson.conf", "[gibson]\ngenerate=true\n[gen-capabilities]\nBlender = Blender 5.3\n");
        EXPECT_EQ(capabilities(), (Capabilities{{"blender", "Blender 5.3"}}));
        EXPECT_EQ(capabilities(), (Capabilities{{"blender", "Blender 5.3"}}));
        // A job on this computer rewrites it: the next call has the new set, by the same rules.
        home.MakeFile("gibson.conf", "[gibson]\ngenerate=true\n[gen-capabilities]\ncomfyui-qwen-image = ComfyUI 0.44  \nbad/name = x\nlong = " +
                                         std::string(300, 'b') + "\n");
        const Capabilities now = capabilities();
        ASSERT_EQ(now.size(), 2u);
        EXPECT_EQ(now.at("comfyui-qwen-image"), "ComfyUI 0.44");
        EXPECT_EQ(now.at("long").size(), 256u);
        // Half written: what it offered stays until the file reads again.
        home.MakeFile("gibson.conf", "[gen-capabilities\nblender = Blender");
        EXPECT_EQ(capabilities(), now);
        home.MakeFile("gibson.conf", "[gen-capabilities]\n");
        EXPECT_TRUE(capabilities().empty());
        // Gone: nothing offered.
        home.MakeFile("gibson.conf", "[gen-capabilities]\nblender = Blender 5.3\n");
        EXPECT_EQ(capabilities().size(), 1u);
        unlink(path.c_str());
        EXPECT_TRUE(capabilities().empty());
    }

    TEST(Config, CapabilitiesSayWhatThisComputerOffersAJob)
    {
        EXPECT_TRUE(Config::Parse("", Defaults(), "/h").genCapabilities.empty());
        const Config set = Config::Parse("[gen-capabilities]\n"
                                         "comfyui-qwen-image = ComfyUI 0.44, Qwen-Image 2.1 int8, http://127.0.0.1:8188\n"
                                         "Hunyuan3D-Paint = Hunyuan3D-2 shape and paint (CUDA), state clay-i23d\n"
                                         "strata-vision = openai:qwen36-35b-a3b@http://{host}:8080/v1\n"
                                         "blender = Blender 5.3; C:\\Blender\\5.3   \n"
                                         "plain =\n",
            Defaults(), "/h");
        // Names folded; the text as written (no escapes read, no list split on ";"), trimmed.
        EXPECT_EQ(set.genCapabilities, (std::map<std::string, std::string>{
                                            {"blender", "Blender 5.3; C:\\Blender\\5.3"},
                                            {"comfyui-qwen-image", "ComfyUI 0.44, Qwen-Image 2.1 int8, http://127.0.0.1:8188"},
                                            {"hunyuan3d-paint", "Hunyuan3D-2 shape and paint (CUDA), state clay-i23d"},
                                            {"plain", ""},
                                            {"strata-vision", "openai:qwen36-35b-a3b@http://{host}:8080/v1"},
                                        }));
        // Bad names are left out; a long text is cut at a character boundary.
        const std::string longText = std::string(255, 'a') + "\xc3\xa9" + "tail";
        const Config odd = Config::Parse("[gen-capabilities]\nbad/name = x\n-dash = x\n" + std::string(33, 'n') + " = x\nlong = " + longText + "\n",
            Defaults(), "/h");
        ASSERT_EQ(odd.genCapabilities.size(), 1u);
        EXPECT_EQ(odd.genCapabilities.at("long"), std::string(255, 'a'));
        EXPECT_EQ(Config::Parse("[gen-capabilities]\nlong = " + std::string(300, 'b') + "\n", Defaults(), "/h").genCapabilities.at("long").size(), 256u);
    }

    TEST(ConfigLlm, DefaultsAndValues)
    {
        const Config none = Config::Parse("", Defaults(), "/h");
        EXPECT_FALSE(none.llmApi);
        EXPECT_FALSE(none.llmServe);
        EXPECT_EQ(none.llmApiPort, 47617);
        EXPECT_EQ(none.llmStreams, 4);
        EXPECT_EQ(none.llmBackend, "http://127.0.0.1:11434");
        const Config set = Config::Parse(
            "[gibson]\nllm-api=true\nllm-serve=true\nllm-api-port=9000\nllm-streams=2\nllm-backend=http://127.0.0.1:8080\n",
            Defaults(), "/h");
        EXPECT_TRUE(set.llmApi);
        EXPECT_TRUE(set.llmServe);
        EXPECT_EQ(set.llmApiPort, 9000);
        EXPECT_EQ(set.llmStreams, 2);
        EXPECT_EQ(set.llmBackend, "http://127.0.0.1:8080");
    }

    TEST(ConfigLlm, OutOfRangeValuesAreIgnored)
    {
        const Config bad = Config::Parse("[gibson]\nllm-api-port=70000\nllm-streams=99\nllm-backend=\n", Defaults(), "/h");
        EXPECT_EQ(bad.llmApiPort, 47617);
        EXPECT_EQ(bad.llmStreams, 4);
        EXPECT_EQ(bad.llmBackend, "http://127.0.0.1:11434");
    }
}
