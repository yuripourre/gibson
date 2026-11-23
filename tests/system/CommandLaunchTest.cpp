#include "CommandLaunch.h"

#include "TempDir.h"
#include "Text.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(CgroupBase, FindsTheUserManagersAppSlice)
    {
        const std::string self = "0::/user.slice/user-1000.slice/user@1000.service/app.slice/app-gnome-gibson-123.scope\n";
        EXPECT_EQ(CgroupBase(self, 1000), "/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service/app.slice/");
    }

    TEST(CgroupBase, FallsBackToTheUid)
    {
        EXPECT_EQ(CgroupBase("0::/init.scope\n", 42), "/sys/fs/cgroup/user.slice/user-42.slice/user@42.service/app.slice/");
        EXPECT_EQ(CgroupBase("", 7), "/sys/fs/cgroup/user.slice/user-7.slice/user@7.service/app.slice/");
    }

    TEST(ChooseShell, KeepsBashAndZsh)
    {
#ifndef _WIN32
        EXPECT_EQ(ChooseShell("/usr/bin/zsh"), "/usr/bin/zsh");
        EXPECT_EQ(ChooseShell("/bin/bash"), "/bin/bash");
        EXPECT_EQ(ChooseShell("/usr/bin/fish"), "/bin/bash");
        EXPECT_EQ(ChooseShell(nullptr), "/bin/bash");
#else
        EXPECT_EQ(ChooseShell("/bin/bash"), "powershell.exe");
        EXPECT_EQ(ChooseShell(nullptr), "powershell.exe");
#endif
    }

    TEST(LaunchArgv, PutsTheTerminalBeforeSystemdRun)
    {
        std::string error;
        const auto argv = LaunchArgv("ptyxis --tab 'with space' --", "gibson-cmd-1-5", "/bin/bash", "echo hi", error);
        ASSERT_TRUE(argv);
#ifndef _WIN32
        EXPECT_EQ(*argv, (std::vector<std::string>{"ptyxis", "--tab", "with space", "--", "systemd-run", "--user", "--scope", "--quiet",
                             "--collect", "--unit=gibson-cmd-1-5", "--", "/bin/bash", "-ic", "echo hi"}));
#else
        EXPECT_EQ(argv->front(), "ptyxis");
        EXPECT_EQ(*std::prev(argv->end(), 4), "powershell.exe");
#endif
    }

#ifndef _WIN32
    TEST(LaunchArgv, RunsSystemdRunInsideATmuxSessionWhenAsked)
    {
        std::string error;
        const auto argv = LaunchArgv("ptyxis --", "gibson-cmd-1-5", "/bin/bash", "echo hi", error, true);
        ASSERT_TRUE(argv);
        EXPECT_EQ(*argv, (std::vector<std::string>{"ptyxis", "--", "tmux", "-L", "gibson", "new-session", "-A", "-s", "gibson-cmd-1-5",
                             "systemd-run", "--user", "--scope", "--quiet", "--collect", "--unit=gibson-cmd-1-5", "--", "/bin/bash", "-ic",
                             "echo hi"}));
    }
#endif

#ifndef _WIN32
    TEST(ReattachArgv, OpensATmuxClientOfTheSessionInTheTerminal)
    {
        std::string error;
        const auto argv = ReattachArgv("ptyxis --", "gibson-cmd-1-5", error);
        ASSERT_TRUE(argv);
        EXPECT_EQ(*argv, (std::vector<std::string>{"ptyxis", "--", "tmux", "-L", "gibson", "attach-session", "-t", "=gibson-cmd-1-5"}));
        EXPECT_FALSE(ReattachArgv("ptyxis 'unclosed", "u", error));
    }
#endif

    TEST(LaunchArgv, ReportsABadTerminalSetting)
    {
        std::string error;
        EXPECT_FALSE(LaunchArgv("ptyxis 'unclosed", "u", "/bin/bash", "x", error));
        EXPECT_FALSE(error.empty());
    }

    TEST(CommandScript, RunsInTheFolderAndRecordsTheExitCode)
    {
#ifndef _WIN32
        // Run the real script, with awkward names, in a plain shell with no terminal.
        TestSupport::TempDir dir;
        dir.MakeFolder("it's here");
        const std::string exitPath = dir / "out \"1\".exit";
        const std::string script = CommandScript(dir / "it's here", "touch made; (exit 3)", exitPath, "a 'name'");
        g_autofree char* quoted = g_shell_quote(script.c_str());
        const std::string command = std::string("/bin/sh -c ") + quoted + " </dev/null >/dev/null";
        [[maybe_unused]] const int status = std::system(command.c_str());
        EXPECT_TRUE(g_file_test((dir / "it's here/made").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_EQ(ParseExitCode(ReadText(exitPath)), 3);
#else
        const std::string script = CommandScript("C:/work", "echo hi", "C:/work/job.exit", "build");
        EXPECT_NE(script.find("job.exit"), std::string::npos);
        EXPECT_NE(script.find("job.pid"), std::string::npos);
#endif
    }

    TEST(ParseExitCode, WaitsForTheWholeLine)
    {
        EXPECT_EQ(ParseExitCode("0\n"), 0);
        EXPECT_EQ(ParseExitCode("127\n"), 127);
        EXPECT_EQ(ParseExitCode("12"), std::nullopt);
        EXPECT_EQ(ParseExitCode(""), std::nullopt);
    }

    TEST(SocketInode, ReadsSocketLinksOnly)
    {
        EXPECT_EQ(SocketInode("socket:[123456]"), 123456u);
        EXPECT_EQ(SocketInode("pipe:[42]"), std::nullopt);
        EXPECT_EQ(SocketInode("/dev/null"), std::nullopt);
    }

    TEST(CpuPercent, IsUsagePerWallTime)
    {
        // 0.5 s of CPU over 1 s of wall time.
        EXPECT_DOUBLE_EQ(CpuPercent(1'500'000, 1'000'000, 2'000'000, 1'000'000), 50);
        // Two cores busy.
        EXPECT_DOUBLE_EQ(CpuPercent(2'000'000, 0, 1'000'000, 0), 200);
        EXPECT_DOUBLE_EQ(CpuPercent(5, 5, 10, 10), 0);
    }
}
