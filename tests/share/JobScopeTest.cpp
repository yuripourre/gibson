#include "Generation.h"
#include "JobScope.h"
#include "TempDir.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr uint64_t Gib = 1024ull * 1024 * 1024;
        constexpr uint64_t Mib = 1024ull * 1024;

        struct Ran
        {
            int exitCode{-1};
            std::string fd4;
        };

        // Runs `argv` with a pipe on fd 4 (where a worker's log goes), as an attached job does.
        Ran RunWithFd4(const std::vector<std::string>& argv)
        {
            int pipe4[2];
            EXPECT_EQ(pipe(pipe4), 0);
            g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_NONE);
            g_subprocess_launcher_take_fd(launcher, pipe4[1], 4);
            // A session of its own, as a gen worker has: a TERM to its group stays there.
            g_subprocess_launcher_set_child_setup(launcher, [](gpointer) { setsid(); }, nullptr, nullptr);
            std::vector<const char*> args;
            for (const std::string& arg : argv)
            {
                args.push_back(arg.c_str());
            }
            args.push_back(nullptr);
            g_autoptr(GError) error = nullptr;
            g_autoptr(GSubprocess) process = g_subprocess_launcher_spawnv(launcher, args.data(), &error);
            EXPECT_NE(process, nullptr) << (error ? error->message : "");
            Ran ran;
            if (process == nullptr)
            {
                close(pipe4[0]);
                return ran;
            }
            g_subprocess_launcher_close(launcher);
            char buffer[4096];
            ssize_t got = 0;
            while ((got = read(pipe4[0], buffer, sizeof(buffer))) > 0)
            {
                ran.fd4.append(buffer, static_cast<size_t>(got));
            }
            close(pipe4[0]);
            g_subprocess_wait(process, nullptr, nullptr);
            ran.exitCode = g_subprocess_get_if_exited(process) ? g_subprocess_get_exit_status(process) : 128 + g_subprocess_get_term_sig(process);
            return ran;
        }
    }

    TEST(JobScope, TheMemoryCapIsWhatGenMemoryMaxSays)
    {
        // auto keeps max(4 GiB, 10%) for the computer.
        EXPECT_EQ(JobMemoryMax("", 123 * Gib), 123 * Gib - (123 * Gib) / 10);
        EXPECT_EQ(JobMemoryMax("auto", 16 * Gib), 12 * Gib);
        EXPECT_EQ(JobMemoryMax("AUTO", 6 * Gib), 2 * Gib);
        EXPECT_EQ(JobMemoryMax("auto", 0), 0u);
        EXPECT_EQ(JobMemoryMax("off", 16 * Gib), 0u);
        EXPECT_EQ(JobMemoryMax("96G", 123 * Gib), 96 * Gib);
        EXPECT_EQ(JobMemoryMax(" 512M ", 16 * Gib), 512 * Mib);
        EXPECT_EQ(JobMemoryMax("2gb", 16 * Gib), 2 * Gib);
        EXPECT_EQ(JobMemoryMax("80%", 100 * Gib), 80 * Gib);
        // Never more than the computer has, never a cap no job could start under.
        EXPECT_EQ(JobMemoryMax("1T", 16 * Gib), 16 * Gib);
        EXPECT_EQ(JobMemoryMax("1M", 16 * Gib), 256 * Mib);
        for (const char* bad : {"lots", "12Q", "-3G", "0%", "120%", "G", "%"})
        {
            EXPECT_EQ(JobMemoryMax(bad, 16 * Gib), std::nullopt) << bad;
        }
    }

    TEST(JobScope, AJobRunsInAScopeOfItsOwnOnlyWhenAsked)
    {
        const std::vector<std::string> argv{"/bin/sh", "-c", "true"};
        EXPECT_EQ(ScopedArgv(argv, "gibson-job-x", GenJobScope{false, 1 * Gib}), argv);
        const std::string unit = JobScopeUnit("ab12-$x/../y");
        EXPECT_EQ(unit.substr(0, 19), "gibson-job-ab12-xy-");
        EXPECT_EQ(unit.size(), 27u);
        EXPECT_NE(JobScopeUnit("attached-2"), JobScopeUnit("attached-2"));
        const std::vector<std::string> scoped = ScopedArgv(argv, "gibson-job-ab", GenJobScope{true, 4 * Gib});
        // By its full path: a detached job is started with execv, which does not search PATH.
        ASSERT_FALSE(scoped.empty());
        EXPECT_TRUE(g_path_is_absolute(scoped[0].c_str())) << scoped[0];
        EXPECT_EQ(scoped[0], SystemdRunPath());
        const std::vector<std::string> want{SystemdRunPath(), "--user", "--scope", "--quiet", "--collect", "--unit=gibson-job-ab",
            "--property=OOMPolicy=continue", "--property=MemoryMax=4294967296", "--property=MemorySwapMax=1073741824", "--", "/bin/sh",
            "-c", "true"};
        EXPECT_EQ(scoped, want);
        // No cap: a scope still, so the kill stays the job's.
        const std::vector<std::string> uncapped = ScopedArgv(argv, "gibson-job-ab", GenJobScope{true, 0});
        EXPECT_EQ(std::count(uncapped.begin(), uncapped.end(), "--property=MemoryMax=0"), 0);
        EXPECT_EQ(uncapped[6], "--property=OOMPolicy=continue");
        EXPECT_EQ(uncapped[7], "--");
    }

    TEST(JobScope, AKillForMemoryIsReportedInWords)
    {
        const std::optional<JobOomReport> report = ParseJobOomReport("1 121231646720 118111600640\n");
        ASSERT_TRUE(report.has_value());
        EXPECT_EQ(report->kills, 1u);
        EXPECT_EQ(DescribeJobOom(*report), "Killed: out of memory (it reached 112.9 GB of the 110.0 GB a job may use).");
        EXPECT_EQ(DescribeJobOom(*ParseJobOomReport("2 1073741824 max")), "Killed: out of memory (it reached 1.0 GB).");
        EXPECT_EQ(ParseJobOomReport("0 100 200"), std::nullopt);
        EXPECT_EQ(ParseJobOomReport("1 100"), std::nullopt);
        EXPECT_EQ(ParseJobOomReport("one 100 200"), std::nullopt);
        EXPECT_EQ(ParseJobOomLine("OOM 1 100 200")->peakBytes, 100u);
        EXPECT_EQ(ParseJobOomLine("PROGRESS 0.5 OOM 1 100 200"), std::nullopt);
    }

    TEST(JobScope, AJobKilledForMemoryEndsWithItsCodeAndWhy)
    {
        GenJobTrace killed;
        killed.status = 137;
        killed.oom = JobOomReport{1, 3 * Gib, 2 * Gib};
        GenJobEnd end = DecideGenJobEnd(killed, 60, true);
        EXPECT_EQ(end.phase, GenJobPhase::Done);
        EXPECT_EQ(end.exitCode, 137);
        EXPECT_EQ(end.outcome, "exit 137: Killed: out of memory (it reached 3.0 GB of the 2.0 GB a job may use).");
        // The supervisor itself gone too: no code, still why.
        killed.status.reset();
        end = DecideGenJobEnd(killed, 60, true);
        EXPECT_EQ(end.phase, GenJobPhase::Failed);
        EXPECT_EQ(end.outcome, "Killed: out of memory (it reached 3.0 GB of the 2.0 GB a job may use).");
        // A cancel or a timeout still says what it was.
        killed.cancelled = true;
        EXPECT_EQ(DecideGenJobEnd(killed, 60, true).phase, GenJobPhase::Cancelled);
    }

    TEST(JobScope, TheWatchShellPassesTheWorkersCodeOnAndSaysNothingElse)
    {
        Ran ran = RunWithFd4(OomWatchedArgv({"/bin/sh", "-c", "echo hello >&4; exit 7"}));
        EXPECT_EQ(ran.exitCode, 7);
        EXPECT_EQ(ran.fd4, "hello\n");
        // The kernel's first choice when memory runs out: the worker inherits the raised score.
        ran = RunWithFd4(OomWatchedArgv({"/bin/sh", "-c", "cat /proc/self/oom_score_adj >&4"}));
        EXPECT_EQ(ran.fd4, "500\n");
        // A TERM to the group reaches the worker (the default action), and its code comes back.
        ran = RunWithFd4(OomWatchedArgv({"/bin/sh", "-c", "kill -TERM 0; sleep 5; exit 3"}));
        EXPECT_EQ(ran.exitCode, 143);
    }

    TEST(JobScope, TheSupervisorScriptStillRuns)
    {
        // The detached supervisor, with its measuring, run as GenJobs runs it.
        TestSupport::TempDir folder;
        const std::vector<std::string> argv = GenSupervisorArgv(60, "/bin/sh", "echo out >&3; exit 5");
        std::vector<const char*> args;
        for (const std::string& arg : argv)
        {
            // GenSupervisorArgv runs `"$2" -lic "$3"`: sh takes -l and -i, quietly.
            args.push_back(arg.c_str());
        }
        args.push_back(nullptr);
        int status = -1;
        ASSERT_TRUE(g_spawn_sync(folder.Path().c_str(), const_cast<char**>(args.data()), nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr,
            nullptr, &status, nullptr));
        g_autofree char* code = nullptr;
        ASSERT_TRUE(g_file_get_contents((folder.Path() + "/status").c_str(), &code, nullptr, nullptr));
        EXPECT_STREQ(g_strstrip(code), "5");
        EXPECT_FALSE(g_file_test((folder.Path() + "/oom").c_str(), G_FILE_TEST_EXISTS));
    }

    // A detached job as GenJobs starts it: its supervisor in a scope, by execv (no PATH search).
    TEST(JobScope, ADetachedJobsSupervisorStartsInItsScope)
    {
        if (!UserScopesWork())
        {
            GTEST_SKIP() << "no systemd user manager makes scopes here";
        }
        TestSupport::TempDir folder;
        const std::vector<std::string> argv = ScopedArgv(GenSupervisorArgv(60, "/bin/sh", "sed -n 's/^0:://p' /proc/self/cgroup >&3; exit 4"),
            JobScopeUnit("test"), GenJobScope{true, 512 * Mib});
        std::vector<const char*> args;
        for (const std::string& arg : argv)
        {
            args.push_back(arg.c_str());
        }
        args.push_back(nullptr);
        int status = -1;
        // No G_SPAWN_SEARCH_PATH: execv, as SpawnDetached runs it.
        ASSERT_TRUE(g_spawn_sync(folder.Path().c_str(), const_cast<char**>(args.data()), nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr,
            nullptr, &status, nullptr));
        g_autofree char* code = nullptr;
        ASSERT_TRUE(g_file_get_contents((folder.Path() + "/status").c_str(), &code, nullptr, nullptr)) << "the supervisor never ran";
        EXPECT_STREQ(g_strstrip(code), "4");
        g_autofree char* log = nullptr;
        ASSERT_TRUE(g_file_get_contents((folder.Path() + "/log").c_str(), &log, nullptr, nullptr));
        EXPECT_NE(std::string(log).find("/gibson-job-test-"), std::string::npos) << log;
    }

    // A real scope with a 64 MiB cap and a worker that wants far more: it is
    // killed alone, the shell around it says so, and its code comes back.
    TEST(JobScope, AWorkerOverItsCapIsKilledAloneAndSaysWhy)
    {
        if (!UserScopesWork())
        {
            GTEST_SKIP() << "no systemd user manager makes scopes here";
        }
        const GenJobScope scope{true, 64 * Mib};
        // tail keeps a line it has not seen the end of: 400 MB of zeros with no newline.
        const std::vector<std::string> worker{"/bin/sh", "-c", "head -c 400000000 /dev/zero | tail > /dev/null"};
        const Ran ran = RunWithFd4(ScopedArgv(OomWatchedArgv(worker), JobScopeUnit("test-" + std::to_string(getpid())), scope));
        EXPECT_EQ(ran.exitCode, 137) << ran.fd4;
        const size_t at = ran.fd4.find("OOM ");
        ASSERT_NE(at, std::string::npos) << ran.fd4;
        const std::optional<JobOomReport> report = ParseJobOomLine(ran.fd4.substr(at, ran.fd4.find('\n', at) - at));
        ASSERT_TRUE(report.has_value()) << ran.fd4;
        EXPECT_GE(report->kills, 1u);
        EXPECT_EQ(report->limitBytes, 64 * Mib);
        EXPECT_GT(report->peakBytes, 32 * Mib);
    }
}
