#include "ClaudeLamps.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        constexpr const char* Terminal = "org.gnome.Terminal";

        OpenWindow Window(uint64_t id, const std::string& title)
        {
            return {id, title, Terminal, false, false};
        }

        ClaudeSession Session(const std::string& pid, const std::string& status, int64_t changedMs, const std::string& name = {})
        {
            return {pid, status, changedMs, "/home/me/" + pid, name};
        }

        std::vector<RunningApp> Apps(std::vector<ClaudeSession> sessions)
        {
            RunningApp terminal{"Terminal", 2e8, 0, 3, Terminal, "claude"};
            terminal.claude = std::move(sessions);
            return {terminal};
        }
    }

    TEST(TitleGlyph, TellsSpinnersFromTheStar)
    {
        EXPECT_EQ(TitleGlyph("◐ Fix the build"), ClaudeGlyph::Spinner);
        EXPECT_EQ(TitleGlyph("◑ Fix the build"), ClaudeGlyph::Spinner);
        EXPECT_EQ(TitleGlyph("◒ x"), ClaudeGlyph::Spinner);
        EXPECT_EQ(TitleGlyph("◓ x"), ClaudeGlyph::Spinner);
        EXPECT_EQ(TitleGlyph("⠋ x"), ClaudeGlyph::Spinner);
        EXPECT_EQ(TitleGlyph("✳ Fix the build"), ClaudeGlyph::Ready);
        EXPECT_EQ(TitleGlyph("~/git"), ClaudeGlyph::None);
        EXPECT_EQ(TitleGlyph(""), ClaudeGlyph::None);
        EXPECT_EQ(TitleGlyph("\xff bad"), ClaudeGlyph::None);
    }

    TEST(ClaudePairing, TheTitleAloneTellsWorkingFromStopped)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "◐ a"), Window(2, "✳ b"), Window(3, "~/git")}, 1000);
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Working);
        EXPECT_EQ(pairing.LampOf(2).state, ClaudeState::Idle);
        EXPECT_EQ(pairing.LampOf(3).state, ClaudeState::None);
        EXPECT_EQ(pairing.LampOf(9).state, ClaudeState::None);
    }

    TEST(ClaudePairing, PairsByTheSessionsName)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "✳ fix-the-build"), Window(2, "✳ other")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "waiting", 1, "fix-the-build"), Session("20", "idle", 1, "src-2b")}), 1000);
        EXPECT_EQ(pairing.PairedPid(1), "10");
        EXPECT_EQ(pairing.LampOf(1), (ClaudeLamp{ClaudeState::Waiting, "/home/me/10"}));
        // Then the last two left pair up.
        EXPECT_EQ(pairing.PairedPid(2), "20");
        EXPECT_EQ(pairing.LampOf(2).state, ClaudeState::Done);
    }

    TEST(ClaudePairing, PairsATitleThatFlipsWithItsSession)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "◐ a"), Window(2, "◐ b")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "busy", 900), Session("20", "busy", 950)}), 1000);
        // Both at work: nothing tells them apart yet.
        EXPECT_EQ(pairing.PairedPid(1), "");
        EXPECT_EQ(pairing.PairedPid(2), "");
        pairing.SeeWindows({Window(1, "◐ a"), Window(2, "✳ b")}, 60000);
        EXPECT_EQ(pairing.LampOf(2).state, ClaudeState::Idle);
        pairing.SeeSessions(Apps({Session("10", "busy", 900), Session("20", "waiting", 59500)}), 60500);
        EXPECT_EQ(pairing.PairedPid(2), "20");
        EXPECT_EQ(pairing.LampOf(2).state, ClaudeState::Waiting);
        // And the one left with the one left.
        EXPECT_EQ(pairing.PairedPid(1), "10");
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Working);
    }

    TEST(ClaudePairing, LeavesTwoFlipsAtOnceUnpaired)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "◐ a"), Window(2, "◐ b"), Window(3, "◐ c")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "busy", 900), Session("20", "busy", 900), Session("30", "busy", 900)}), 1000);
        pairing.SeeWindows({Window(1, "✳ a"), Window(2, "✳ b"), Window(3, "◐ c")}, 60000);
        pairing.SeeSessions(Apps({Session("10", "idle", 60100), Session("20", "waiting", 60200), Session("30", "busy", 900)}), 60500);
        EXPECT_EQ(pairing.PairedPid(1), "");
        EXPECT_EQ(pairing.PairedPid(2), "");
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Idle);
        // Window 3 and session 30 are the only ones at work: none other fits them.
        EXPECT_EQ(pairing.PairedPid(3), "");
    }

    TEST(ClaudePairing, AFlipTooFarFromTheSessionsDoesNotPair)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "◐ a"), Window(2, "◐ b")}, 1000);
        pairing.SeeWindows({Window(1, "✳ a"), Window(2, "◐ b")}, 60000);
        pairing.SeeSessions(Apps({Session("10", "idle", 10000), Session("20", "busy", 900)}), 60500);
        EXPECT_EQ(pairing.PairedPid(1), "");
    }

    TEST(ClaudePairing, ANewTitleUnpairs)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "✳ a")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 1000);
        ASSERT_EQ(pairing.PairedPid(1), "10");
        // Another tab came forward.
        pairing.SeeWindows({Window(1, "✳ b")}, 2000);
        EXPECT_EQ(pairing.PairedPid(1), "");
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Idle);
    }

    TEST(ClaudePairing, APairThatKeepsDisagreeingComesApart)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "✳ a")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 1000);
        ASSERT_EQ(pairing.PairedPid(1), "10");
        // The title says it is at work; the session file has not caught up.
        pairing.SeeWindows({Window(1, "◐ a")}, 2000);
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Working);
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 2000);
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 4000);
        EXPECT_EQ(pairing.PairedPid(1), "10");
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 5500);
        EXPECT_EQ(pairing.PairedPid(1), "");
    }

    TEST(ClaudePairing, CatchingUpKeepsThePair)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "◐ a")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "busy", 1)}), 1000);
        ASSERT_EQ(pairing.PairedPid(1), "10");
        pairing.SeeWindows({Window(1, "✳ a")}, 2000);
        // Stopped, but the session has yet to say why.
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Idle);
        pairing.SeeSessions(Apps({Session("10", "busy", 1)}), 2000);
        pairing.SeeSessions(Apps({Session("10", "waiting", 2100)}), 3000);
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Waiting);
        pairing.SeeSessions(Apps({Session("10", "shell", 9000)}), 9000);
        EXPECT_EQ(pairing.LampOf(1).state, ClaudeState::Done);
        EXPECT_EQ(pairing.PairedPid(1), "10");
    }

    TEST(ClaudePairing, AnExitedSessionOrAClosedWindowUnpairs)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({Window(1, "✳ a")}, 1000);
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 1000);
        ASSERT_EQ(pairing.PairedPid(1), "10");
        pairing.SeeSessions(Apps({}), 2000);
        EXPECT_EQ(pairing.PairedPid(1), "");
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 3000);
        ASSERT_EQ(pairing.PairedPid(1), "10");
        pairing.SeeWindows({}, 4000);
        EXPECT_EQ(pairing.PairedPid(1), "");
    }

    TEST(ClaudePairing, OnlyPairsWithinOneTerminal)
    {
        ClaudePairing pairing;
        pairing.SeeWindows({{1, "✳ a", "org.gnome.Console", false, false}}, 1000);
        pairing.SeeSessions(Apps({Session("10", "idle", 1)}), 1000);
        EXPECT_EQ(pairing.PairedPid(1), "");
    }

    TEST(ClaudeLampLine, SaysTheStateAndTheFolder)
    {
        EXPECT_EQ(ClaudeLampLine({ClaudeState::Waiting, "/home/me/src"}, "/home/me"), "Claude: waiting for an answer · ~/src");
        EXPECT_EQ(ClaudeLampLine({ClaudeState::Working, "/home/mel"}, "/home/me"), "Claude: working · /home/mel");
        EXPECT_EQ(ClaudeLampLine({ClaudeState::Idle, ""}, "/home/me"), "Claude: stopped (waiting or done)");
        EXPECT_EQ(ClaudeLampLine({ClaudeState::Done, "/home/me"}, "/home/me"), "Claude: done · ~");
        EXPECT_EQ(ClaudeLampLine({}, "/home/me"), "");
    }
}
