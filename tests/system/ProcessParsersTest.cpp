#include "ProcessParsers.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(ForegroundCommand, IsTheLeaderOfTheForegroundGroup)
    {
        const std::vector<ProcessStat> processes{{"10", "bash\n", "10 (bash) S 1 10 10 0 20\n"},
            {"20", "claude\n", "20 (claude) S 10 20 10 0 20\n"}};
        EXPECT_EQ(ForegroundCommand(processes), "claude");
    }

    TEST(ForegroundCommand, AShellIsTheTerminalSittingIdle)
    {
        const std::vector<ProcessStat> processes{{"10", "bash\n", "10 (bash) S 1 10 10 0 10\n"}};
        EXPECT_TRUE(ForegroundCommand(processes).empty());
        EXPECT_TRUE(ForegroundCommand({}).empty());
        EXPECT_TRUE(ForegroundCommand({{"10", "claude\n", "not a stat"}}).empty());
    }

    TEST(ForegroundCommand, ReadsACommThatContainsSpaces)
    {
        const std::vector<ProcessStat> processes{{"12", "my app\n", "12 (my app) S 1 12 12 0 12\n"}};
        EXPECT_EQ(ForegroundCommand(processes), "my app");
    }

    TEST(ForegroundCommand, NamesAVersionedProgramByItsFolder)
    {
        // `claude --resume` runs as its version.
        const std::vector<ProcessStat> processes{{"10", "bash\n", "10 (bash) S 1 10 10 34816 20\n"},
            {"20", "2.1.328\n", "20 (2.1.328) S 10 20 10 34816 20\n", "/home/me/.local/share/claude/versions/2.1.328"}};
        EXPECT_EQ(ForegroundCommand(processes), "claude");
    }

    TEST(Ppid, IsTheSecondFieldAfterComm)
    {
        EXPECT_EQ(Ppid("42 (claude) S 10 42 10 0 20\n"), "10");
        EXPECT_TRUE(Ppid("not a stat").empty());
    }

    TEST(ProcessName, IsTheCommUnlessThatIsAVersion)
    {
        EXPECT_EQ(ProcessName("python3\n", "/usr/bin/python3.14"), "python3");
        EXPECT_EQ(ProcessName("2.1.328\n", "/home/me/.local/share/claude/versions/2.1.328"), "claude");
        EXPECT_EQ(ProcessName("1.4\n", "/opt/tool/1.4/bin/1.4"), "tool");
        // Nothing better to go by.
        EXPECT_EQ(ProcessName("2.1\n", ""), "2.1");
        EXPECT_EQ(ProcessName("2.1\n", "/2.1"), "2.1");
    }

    TEST(UserName, FindsTheUidsLine)
    {
        const char* passwd = "root:x:0:0:Super User:/root:/bin/bash\n"
                             "systemd-resolve:x:193:193:systemd Resolver:/:/usr/sbin/nologin\n"
                             "me:x:1000:1000::/home/me:/bin/bash\n";
        EXPECT_EQ(UserName(passwd, 0), "root");
        EXPECT_EQ(UserName(passwd, 193), "systemd-resolve");
        EXPECT_EQ(UserName(passwd, 1000), "me");
        // 10 is not 1000's prefix, nor a gid.
        EXPECT_TRUE(UserName(passwd, 10).empty());
        EXPECT_TRUE(UserName("garbage\n", 0).empty());
    }

    TEST(AppImageDirIcon, IsTheMountsDirIcon)
    {
        EXPECT_EQ(AppImageDirIcon("/tmp/.mount_CursorLbBcaf/usr/share/cursor/cursor"), "/tmp/.mount_CursorLbBcaf/.DirIcon");
        EXPECT_TRUE(AppImageDirIcon("/usr/bin/firefox").empty());
        EXPECT_TRUE(AppImageDirIcon("/tmp/.mount_CursorLbBcaf").empty());
    }

    namespace
    {
        constexpr const char* ClaudeStat = "20 (claude) S 10 20 10 34816 20 0 0 0 0 0 0 0 0 0 20 0 1 0 6690626 0 0\n";
    }

    TEST(ParseClaudeSession, ReadsTheSessionFile)
    {
        const char* json = R"({"pid":20,"sessionId":"27a0","cwd":"/home/me/git/gib\"son\u00e9","startedAt":1795121825474,"procStart":"6690626",)"
                           R"("version":"2.1.328","peerFeatures":["notify_idle","reply_across_default_dirs"],"nested":{"status":"no"},)"
                           R"("kind":"interactive","name":"gibson-5d","status":"busy","updatedAt":1795121917376,"statusUpdatedAt":1795121917376})";
        const auto session = ParseClaudeSession(json, ClaudeStat);
        ASSERT_TRUE(session);
        EXPECT_EQ(session->pid, "20");
        EXPECT_EQ(session->status, "busy");
        EXPECT_EQ(session->statusChangedMs, 1795121917376);
        EXPECT_EQ(session->cwd, "/home/me/git/gib\"son\xc3\xa9");
        EXPECT_EQ(session->name, "gibson-5d");
    }

    TEST(ParseClaudeSession, RefusesAnEarlierProcessWithThePid)
    {
        EXPECT_FALSE(ParseClaudeSession(R"({"pid":20,"procStart":"42","status":"busy"})", ClaudeStat));
        EXPECT_FALSE(ParseClaudeSession(R"({"pid":20,"status":"busy"})", ClaudeStat));
    }

    TEST(ParseClaudeSession, NeedsAStatusAndAnObject)
    {
        EXPECT_FALSE(ParseClaudeSession(R"({"pid":20,"procStart":"6690626"})", ClaudeStat));
        EXPECT_FALSE(ParseClaudeSession("", ClaudeStat));
        EXPECT_FALSE(ParseClaudeSession(R"({"pid":20,"procStart":"6690626","status":"bu)", ClaudeStat));
        EXPECT_FALSE(ParseClaudeSession("[1,2]", ClaudeStat));
        const auto session = ParseClaudeSession(R"( { "pid" : 20 , "procStart" : "6690626" , "status" : "shell" } )", ClaudeStat);
        ASSERT_TRUE(session);
        EXPECT_EQ(session->status, "shell");
        EXPECT_EQ(session->statusChangedMs, 0);
    }
}
