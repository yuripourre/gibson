#pragma once

#include <string>

namespace Gibson
{
    // Whether a file came from another computer (it carries the sender's
    // mark, sits in a Received folder, or in the cache of fetched files).
    // Such files are shown as plain things and never launched as programs.
    bool FromAnotherComputer(const std::string& path);
}
