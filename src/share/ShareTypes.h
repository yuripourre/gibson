#pragma once

// The plain values ShareService and its parts report to the app.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // Pairing prompts expire.
    constexpr int PairPromptSeconds = 60;
    constexpr int MaxListItems = 2000;

    struct PairPrompt
    {
        std::string fingerprint;
        std::string name;
        std::string code;
    };

    // A stranger wants to pair; the callee calls `answer(true)` to accept.
    using AskPairing = std::function<void(const PairPrompt&, std::function<void(bool)> answer)>;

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

    // How pairing went, as the one who asked sees it.
    struct PairProgress
    {
        // Shown on both screens; set when the peer has been asked.
        std::string code;
        bool finished{};
        bool accepted{};
        std::string error;
        // With the code: this side's answer, true only when the other screen shows
        // the same code (or the computer is known some other way, as over SSH).
        // Nothing is paired here until it is called with true.
        std::function<void(bool matches)> confirm;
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
