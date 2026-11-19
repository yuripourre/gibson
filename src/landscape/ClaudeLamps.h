#pragma once

// Whether the Claude Code session in a terminal window is working, waiting
// for an answer, or done.
//
// A window's title tells part of it: Claude Code puts a spinner in front
// ("◐ Fix the build") while it works and "✳" once it stops, whether it stopped
// to ask something or because it is done. Its session file
// (ClaudeSession::status) tells all of it, but says nothing of the window it
// is in. So ClaudePairing pairs a window with a session when it can be sure:
//   - the title, without its mark, is the session's name;
//   - the title's mark flipped within a moment of the session's status, the
//     same way, and no other window or session of the terminal did;
//   - or only one of each is left in the terminal.
// A pair comes apart when the window or the process goes away, when the title
// says something else (another tab came forward), or when the two disagree
// for a while. Until a window is paired, its title alone says what it can.

#include "OpenWindows.h"
#include "SystemMonitor.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    enum class ClaudeGlyph
    {
        None,
        // A spinner frame: at work.
        Spinner,
        // "✳": stopped, waiting or done.
        Ready,
    };
    // The mark in front of `title`.
    ClaudeGlyph TitleGlyph(const std::string& title);

    enum class ClaudeState
    {
        None,
        Working,
        // Asking something: a question, or leave to run a tool.
        Waiting,
        Done,
        // Stopped, but not yet paired with its session: waiting or done.
        Idle,
    };

    struct ClaudeLamp
    {
        ClaudeState state{};
        // The paired session's folder; empty until paired.
        std::string cwd{};

        bool operator==(const ClaudeLamp&) const = default;
    };

    // "Claude: waiting for an answer · ~/src" for a hover card; empty for None.
    std::string ClaudeLampLine(const ClaudeLamp& lamp, const std::string& home);

    class ClaudePairing
    {
    public:
        // How far apart a title's flip and its session's may be.
        static constexpr int64_t FlipWindowMs = 2000;
        // How long a pair may disagree before it comes apart.
        static constexpr int64_t DisagreeMs = 3000;

        // The desktop's windows now, at `nowMs` (milliseconds since the epoch,
        // the clock ClaudeSession::statusChangedMs is on).
        void SeeWindows(const std::vector<OpenWindow>& windows, int64_t nowMs);
        // The running apps now, with their Claude sessions: pairs what it can.
        void SeeSessions(const std::vector<RunningApp>& apps, int64_t nowMs);

        // The lamp for window `windowId`.
        ClaudeLamp LampOf(uint64_t windowId) const;
        // The pid of the session paired with `windowId`, or empty.
        std::string PairedPid(uint64_t windowId) const;

    private:
        struct Seen
        {
            ClaudeGlyph glyph{};
            std::string text;
            // When the mark last went between Spinner and Ready; 0 before that.
            int64_t flippedMs{};
        };
        struct Pair
        {
            ClaudeSession session;
            // Since when the title and the session disagree; 0 while they agree.
            int64_t disagreeSinceMs{};
        };

        void Bind(uint64_t windowId, const ClaudeSession& session);

        std::vector<OpenWindow> m_last;
        std::map<uint64_t, Seen> m_windows;
        std::map<uint64_t, Pair> m_pairs;
    };
}
