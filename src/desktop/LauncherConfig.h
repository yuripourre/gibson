#pragma once

// gibson-supervisor.ini, written by `make install` beside gibson-supervisor.exe:
// what a login start (from the Run key) lacks next to an MSYS2 shell, so that
// Gibson finds its DLLs, and bash is MSYS's rather than WSL's.
//
//   path=C:\msys64\ucrt64\bin     (one per folder, put first on PATH in this order)
//   msystem=UCRT64

#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    struct LauncherConfig
    {
        std::vector<std::string> path;
        std::string msystem;
    };

    // Unknown keys, blank lines and lines starting with '#' or ';' are skipped.
    LauncherConfig ParseLauncherConfig(std::string_view text);

    // `current` (folders split by `separator`) with `first` in front, each
    // once: a folder already there moves to the front. Folders compare without
    // case and without a trailing slash, as Windows does.
    std::string PrependPath(const std::vector<std::string>& first, std::string_view current, char separator = ';');
}
