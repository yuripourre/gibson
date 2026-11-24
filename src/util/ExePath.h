#pragma once

#include <string>

namespace Gibson
{
    // The running program's path. Linux reads /proc/self/exe; Windows asks the loader.
    std::string ExecutablePath();

    // macOS, a copy that carries its libraries (scripts/macos-cross.sh): GIO's
    // TLS module is in lib/gibson/gio/modules beside bin/, not where GLib was built
    // to look, so GIO_MODULE_DIR points there unless it is set already. Call
    // first thing in main, before GIO is used. Elsewhere it does nothing.
    void UseBundledGioModules();
}
