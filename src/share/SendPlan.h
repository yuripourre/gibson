#pragma once

// What a drop of files and folders turns into: the folders to make and the
// files to send, in order, walked from the disk. Links, devices and names
// that may not be sent are skipped.

#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    constexpr int MaxFilesPerSend = 10000;

    struct SendOp
    {
        bool makeFolder{};
        std::string folder;
        std::string name;
        std::string path;
        uint64_t size{};
    };

    struct SendPlan
    {
        std::vector<SendOp> ops;
        uint64_t bytes{};
        int files{};
        int skipped{};
    };

    // Adds `path` (and what is inside it) to `plan`, to arrive under `folder`.
    void PlanPath(const std::string& path, const std::string& folder, int depth, SendPlan& plan);

    // What a door calls a drop: the first name, and how many more.
    std::string LabelFor(const std::vector<std::string>& paths);
}
