#pragma once

// The commands behind updating Gibson from another computer, as plain
// functions so they can be tested without running anything.

#include <string>
#include <vector>

namespace Gibson
{
    // Where the archive of the source tree is made before it is sent.
    constexpr const char* OutgoingArchiveName = "outgoing.tar.gz";

    // A folder that holds a Gibson source tree (it has its CMakeLists.txt and Makefile).
    bool IsSourceTree(const std::string& folder);
    // The tree this Gibson was built from: where `make install` recorded it, or
    // the folder above the running binary's when it runs from a build folder.
    // Empty when it cannot be found.
    std::string FindSourceTree();

    // tar, packing the tree without its build folder, its history and its caches.
    std::vector<std::string> ArchiveCommand(const std::string& sourceFolder, const std::string& archive);

    // What starts apply-update.sh so that it outlives Gibson, which it restarts:
    // in a systemd user unit when there is one, else in a session of its own.
    std::vector<std::string> ApplyCommand(const std::string& script, const std::string& archive, const std::string& sourceFolder,
        const std::string& sender, const std::string& unit, bool haveSystemdRun);

    // Whether what apply-update.sh added to its log (from where it was when the
    // install started) says it ended, built or not: "done" or "FAILED: ...".
    bool InstallLogEnded(const std::string& added);
}
