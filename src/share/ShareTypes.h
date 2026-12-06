#pragma once

// The plain values ShareService and its parts report to the app.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    constexpr int MaxListItems = 2000;

    struct RemoteItem
    {
        std::string name;
        bool directory{};
        uint64_t size{};
        double mtime{};
    };

    struct RemoteListing
    {
        bool ok{};
        std::string error;
        std::vector<RemoteItem> items;
    };

    // How pairing went, as the one who asked sees it: logging in to the other computer with ssh.
    struct PairProgress
    {
        bool finished{};
        bool accepted{};
        std::string error;
    };

    struct SendProgress
    {
        // 0..1.
        float fraction{};
        std::string current;
        int filesDone{};
        int filesTotal{};
        bool finished{};
        bool ok{};
        std::string error;
        // On a drop's last callback: it emptied the line of sends to that
        // computer, with how many files went over in all, and how many drops failed.
        bool queueDone{};
        int queueFiles{};
        int queueFailures{};
    };
}
