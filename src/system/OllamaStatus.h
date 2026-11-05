#pragma once

#include "HostFiles.h"
#include "SystemMonitor.h"

namespace Gibson
{
    constexpr int OllamaApiPort = 11434;

    bool OllamaListening(const SystemSnapshot& snapshot);
    bool OllamaBinaryInstalled(const HostFiles& files);
}
