#include "ServiceCatalog.h"

#include "FakeFiles.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        const char* const OllamaManifest = "# a comment\nid=ollama\nlabel=Ollama\nports=11434, 11435\nbinaries=/usr/bin/ollama, ~/.local/bin/ollama\nicon=/x/ollama.svg\n";
    }

    TEST(ServiceCatalog, ParsesAManifest)
    {
        const std::optional<ServiceSpec> spec = ParseServiceSpec(OllamaManifest);
        ASSERT_TRUE(spec.has_value());
        EXPECT_EQ(spec->id, "ollama");
        EXPECT_EQ(spec->label, "Ollama");
        EXPECT_EQ(spec->ports, (std::vector<int>{11434, 11435}));
        EXPECT_EQ(spec->binaries.size(), 2u);
        EXPECT_EQ(spec->icon, "/x/ollama.svg");
        EXPECT_TRUE(spec->model.empty());
        EXPECT_EQ(ParseServiceSpec("id=ollama\nports=11434\nmodel=/x/ollama.glb\n")->model, "/x/ollama.glb");
        EXPECT_FALSE(ParseServiceSpec("id=ollama\nports=11434\n")->roams);
        EXPECT_TRUE(ParseServiceSpec("id=claude\nprocesses=claude\nroams=yes\n")->roams);
        EXPECT_FALSE(ParseServiceSpec("id=claude\nprocesses=claude\nroams=no\n")->roams);
    }

    TEST(ServiceCatalog, ManifestNeedsAnIdAndAValidPort)
    {
        EXPECT_FALSE(ParseServiceSpec("ports=80\n").has_value());
        EXPECT_FALSE(ParseServiceSpec("id=x\n").has_value());
        EXPECT_FALSE(ParseServiceSpec("id=x\nprocesses=\n").has_value());
        EXPECT_FALSE(ParseServiceSpec("id=x\nports=0, 70000, abc\n").has_value());
        const std::optional<ServiceSpec> spec = ParseServiceSpec("id=x\nports=0, 80, abc\n");
        ASSERT_TRUE(spec.has_value());
        EXPECT_EQ(spec->ports, (std::vector<int>{80}));
        EXPECT_EQ(spec->label, "x");
    }

    TEST(ServiceCatalog, FindsAServiceByAnyOfItsPorts)
    {
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec(OllamaManifest));
        catalog.Add(*ParseServiceSpec("id=web\nports=80\n"));
        ASSERT_NE(catalog.ForPort(11435), nullptr);
        EXPECT_EQ(catalog.ForPort(11435)->id, "ollama");
        EXPECT_EQ(catalog.ForPort(80)->id, "web");
        EXPECT_EQ(catalog.ForPort(81), nullptr);
    }

    TEST(ServiceCatalog, ALaterManifestOfTheSameIdReplaces)
    {
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=x\nports=80\n"));
        catalog.Add(*ParseServiceSpec("id=x\nports=81\n"));
        EXPECT_EQ(catalog.All().size(), 1u);
        EXPECT_EQ(catalog.ForPort(80), nullptr);
        EXPECT_NE(catalog.ForPort(81), nullptr);
    }

    TEST(ServiceCatalog, LoadsEveryIniInTheFolders)
    {
        TestSupport::FakeFiles files;
        files.Add("/a/ollama.ini", OllamaManifest);
        files.Add("/a/readme.txt", "id=no\nports=1\n");
        files.Add("/b/ollama.ini", "id=ollama\nlabel=Mine\nports=11434\n");
        const ServiceCatalog catalog = LoadServiceCatalog({"/a", "/b"}, files);
        ASSERT_EQ(catalog.All().size(), 1u);
        EXPECT_EQ(catalog.All()[0].label, "Mine");
    }

    TEST(ServiceCatalog, InstalledPortsListServicesWhoseProgramExists)
    {
        TestSupport::FakeFiles files;
        files.Add("/usr/bin/ollama", "bin");
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec(OllamaManifest));
        catalog.Add(*ParseServiceSpec("id=web\nports=80\nbinaries=/usr/bin/nginx\n"));
        EXPECT_EQ(catalog.InstalledPorts(files), (std::vector<int>{11434}));
    }

    TEST(ServiceCatalog, FindsAServiceByTheProcessThatListens)
    {
        const std::optional<ServiceSpec> spec = ParseServiceSpec("id=hermes\nlabel=Hermes\nprocesses=hermes, hermes-gateway\n");
        ASSERT_TRUE(spec.has_value());
        EXPECT_TRUE(spec->ports.empty());
        ServiceCatalog catalog;
        catalog.Add(*spec);
        catalog.Add(*ParseServiceSpec(OllamaManifest));
        ASSERT_NE(catalog.ForProcess("hermes-gateway"), nullptr);
        EXPECT_EQ(catalog.ForProcess("hermes")->label, "Hermes");
        EXPECT_EQ(catalog.ForProcess("python3"), nullptr);
        EXPECT_EQ(catalog.ForProcess(""), nullptr);
        // Without ports it has none to list as installed.
        TestSupport::FakeFiles files;
        catalog.Add(*ParseServiceSpec("id=hermes\nprocesses=hermes\nbinaries=/usr/bin/hermes\n"));
        files.Add("/usr/bin/hermes", "bin");
        EXPECT_TRUE(catalog.InstalledPorts(files).empty());
    }

    TEST(ServiceCatalog, FindsAServiceByPatternUserOrId)
    {
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=gibson\nports=47616\nprocesses=gibson, gibson_*\n"));
        catalog.Add(*ParseServiceSpec("id=dns\nports=53\nusers=passim, systemd-resolve\n"));
        EXPECT_EQ(catalog.ForProcess("gibson")->id, "gibson");
        // A test binary, cut to 15 characters as /proc/pid/comm keeps it.
        EXPECT_EQ(catalog.ForProcess("gibson_share_te")->id, "gibson");
        EXPECT_EQ(catalog.ForProcess("gibsonx"), nullptr);
        EXPECT_EQ(catalog.ForUser("passim")->id, "dns");
        EXPECT_EQ(catalog.ForUser("root"), nullptr);
        EXPECT_EQ(catalog.ForUser(""), nullptr);
        EXPECT_EQ(catalog.ForId("dns")->id, "dns");
        EXPECT_EQ(catalog.ForId("nope"), nullptr);
        // A user alone is enough for a manifest.
        EXPECT_TRUE(ParseServiceSpec("id=cache\nusers=passim\n").has_value());
    }

    TEST(ServiceCatalog, ACommandLineClaimNeedsTheProgram)
    {
        ServiceCatalog catalog;
        catalog.Add(*ParseServiceSpec("id=comfyui\nlabel=ComfyUI\nports=8188\ncmdline=*Comfy*\nbinaries=/opt/ComfyUI/main.py\n"));
        catalog.Add(*ParseServiceSpec("id=ollama\nports=11434\n"));
        catalog.Add(*ParseServiceSpec("id=hermes\nprocesses=hermes\n"));
        EXPECT_EQ(catalog.ForPort(8188)->cmdline, (std::vector<std::string>{"*Comfy*"}));
        // The folder or the arguments say ComfyUI, in any case.
        EXPECT_EQ(catalog.ForListener(8188, "python3", "", "/home/x/ComfyUI python main.py")->id, "comfyui");
        EXPECT_EQ(catalog.ForListener(8188, "python3", "", "python -m comfyui")->id, "comfyui");
        // Another program on the same port is not ComfyUI. A port with no such claim still is its service.
        EXPECT_EQ(catalog.ForListener(8188, "python3", "", "python main.py"), nullptr);
        EXPECT_EQ(catalog.ForListener(8188, "hermes", "", "python main.py")->id, "hermes");
        EXPECT_EQ(catalog.ForListener(11434, "python3", "", "")->id, "ollama");
        TestSupport::FakeFiles files;
        EXPECT_TRUE(catalog.InstalledPorts(files).empty());
        files.Add("/opt/ComfyUI/main.py", "py");
        EXPECT_EQ(catalog.InstalledPorts(files), (std::vector<int>{8188}));
    }
}
