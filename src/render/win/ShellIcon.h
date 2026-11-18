#pragma once

// A program's or shortcut's icon as a picture (Windows: no icon theme names
// the apps, but every .exe carries its own).

#include <gdk-pixbuf/gdk-pixbuf.h>

#include <string>

namespace Gibson
{
    // RGBA, `size` pixels square, or null. Runs on any thread.
    GdkPixbuf* ShellIconPixbuf(const std::string& path, int size);
}
