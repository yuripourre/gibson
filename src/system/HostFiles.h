#pragma once

// How the probes see the machine: its files, folders and disks. The real one
// reads them; tests give a fake.

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct DiskSpace
    {
        double total{};
        double used{};
    };

    class HostFiles
    {
    public:
        virtual ~HostFiles() = default;
        // The whole file, or empty when it cannot be read.
        virtual std::string Read(const std::string& path) const;
        // The names in a folder, or none when it cannot be read.
        virtual std::vector<std::string> List(const std::string& folder) const;
        // Size and use of the file system holding `path`, if it has any.
        virtual std::optional<DiskSpace> Space(const std::string& path) const;
        // The target of a symlink, or empty when `path` is not one.
        virtual std::string Link(const std::string& path) const;
        // Where `path` leads with symlinks followed, or `path` itself.
        virtual std::string Resolve(const std::string& path) const;
        // Whether `path` is there (a symlink counts when its target is).
        virtual bool Exists(const std::string& path) const;
    };
}
