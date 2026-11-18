#pragma once

#include <string>

namespace Gibson
{
    // The running program's path. Linux reads /proc/self/exe; Windows asks the loader.
    std::string ExecutablePath();
}
