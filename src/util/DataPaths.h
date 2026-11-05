#pragma once

#include <string>

namespace Gibson
{
    constexpr const char* OllamaLandscapeIconId = "gibson-ollama";
    constexpr const char* OllamaIconRelativePath = "icons/ollama.svg";

    std::string ShareDataFile(const char* relativePath);
}
