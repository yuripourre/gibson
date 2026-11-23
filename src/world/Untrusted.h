#pragma once

#include <string>

namespace Gibson
{
    // Whether a file came from another computer (it carries the sender's
    // mark, sits in a Received folder, or in the cache of fetched files).
    // Such files are shown as plain things and never launched as programs.
    bool FromAnotherComputer(const std::string& path);
    // Whether `path` is inside `folder` (on Windows with either slash, in any case).
    bool UnderFolder(const std::string& path, const std::string& folder);
    // Marks `path` as from the computer `fingerprint`, as received files are, so a
    // copy kept somewhere else is still never launched. False when it cannot.
    bool MarkFromAnotherComputer(const std::string& path, const std::string& fingerprint);
    // Whether a file from another computer is a program or a package (an ELF or
    // Windows executable, an AppImage, a .jar, an installer…), which Gibson
    // refuses to open for it, or a script or launcher, which it shows as text.
    enum class ForeignKind
    {
        Plain,
        Text,    // a launcher (.desktop) or a script: shown as text, never run
        Program, // refused
    };
    ForeignKind KindOfForeignFile(const std::string& path);
}
