#include "FakeFiles.h"
#include "OllamaStatus.h"

#include <gtest/gtest.h>

namespace Gibson
{
    using TestSupport::FakeFiles;

    TEST(OllamaStatus, BinaryLooksInStandardPaths)
    {
        FakeFiles files;
        files.Add("/usr/bin/ollama", "bin");
        EXPECT_TRUE(OllamaBinaryInstalled(files));
    }

    TEST(OllamaStatus, ListeningPortMeansRunning)
    {
        SystemSnapshot snapshot;
        snapshot.listening = {22, OllamaApiPort};
        EXPECT_TRUE(OllamaListening(snapshot));
        snapshot.listening = {22};
        EXPECT_FALSE(OllamaListening(snapshot));
    }
}
