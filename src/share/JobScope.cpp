#include "JobScope.h"

#include "VideoParsers.h"

#include <glib.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <iostream>
#include <mutex>

namespace Gibson
{
    namespace
    {
        constexpr uint64_t Kib = 1024;
        constexpr uint64_t Mib = Kib * 1024;
        constexpr uint64_t Gib = Mib * 1024;
        // What a computer keeps for itself under the default cap.
        constexpr uint64_t AutoReserve = 4 * Gib;
        constexpr uint64_t AutoReserveTenths = 10;
        // A cap below this is a typo: no job could start.
        constexpr uint64_t SmallestCap = 256 * Mib;
        // Swap a job may use beside its cap, as a share of the cap: some, so a
        // brief peak pages out, not so much that the computer thrashes.
        constexpr uint64_t SwapShare = 4;
        constexpr const char* OomPrefix = "OOM ";

        std::optional<uint64_t> Whole(std::string_view text)
        {
            uint64_t value = 0;
            const char* end = text.data() + text.size();
            const auto [at, error] = std::from_chars(text.data(), end, value);
            if (error != std::errc{} || at != end || text.empty())
            {
                return std::nullopt;
            }
            return value;
        }

        std::string Trim(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
            {
                text.remove_suffix(1);
            }
            return std::string(text);
        }

        std::string Gigabytes(uint64_t bytes)
        {
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f GB", static_cast<double>(bytes) / static_cast<double>(Gib));
            return text;
        }
    }

    std::optional<uint64_t> JobMemoryMax(std::string_view setting, uint64_t total)
    {
        std::string text = Trim(setting);
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (text == "off" || text == "none" || text == "0")
        {
            return 0;
        }
        uint64_t cap = 0;
        if (text.empty() || text == "auto")
        {
            if (total == 0)
            {
                return 0;
            }
            const uint64_t reserve = std::max(AutoReserve, total / AutoReserveTenths);
            cap = total > reserve ? total - reserve : total / 2;
        }
        else if (text.back() == '%')
        {
            const std::optional<uint64_t> percent = Whole(std::string_view(text).substr(0, text.size() - 1));
            if (!percent || *percent == 0 || *percent > 100 || total == 0)
            {
                return std::nullopt;
            }
            cap = total / 100 * *percent;
        }
        else
        {
            uint64_t unit = 1;
            std::string_view number = text;
            if (number.back() == 'b')
            {
                number.remove_suffix(1);
            }
            if (!number.empty())
            {
                switch (number.back())
                {
                case 'k': unit = Kib; break;
                case 'm': unit = Mib; break;
                case 'g': unit = Gib; break;
                case 't': unit = Gib * 1024; break;
                default: break;
                }
                if (unit != 1)
                {
                    number.remove_suffix(1);
                }
            }
            const std::optional<uint64_t> value = Whole(number);
            if (!value || *value == 0 || *value > UINT64_MAX / unit)
            {
                return std::nullopt;
            }
            cap = *value * unit;
        }
        if (total > 0)
        {
            cap = std::min(cap, total);
        }
        return std::max(cap, SmallestCap);
    }

    std::string JobScopeUnit(std::string_view key)
    {
        std::string unit = "gibson-job-";
        for (const char c : key)
        {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '-')
            {
                unit += c;
            }
        }
        // Keys like "attached-2" start again with every Gibson, and a job from before a restart may
        // still hold its scope: a random tail keeps two from ever sharing a name.
        char tail[16];
        std::snprintf(tail, sizeof(tail), "-%08x", g_random_int());
        return unit + tail;
    }

    std::string SystemdRunPath()
    {
        static const std::string path = [] {
            g_autofree char* found = g_find_program_in_path("systemd-run");
            return std::string(found != nullptr ? found : "/usr/bin/systemd-run");
        }();
        return path;
    }

    std::vector<std::string> ScopedArgv(const std::vector<std::string>& argv, const std::string& unit, const GenJobScope& scope)
    {
        if (!scope.use)
        {
            return argv;
        }
        // By its full path: a detached job is started with execv, which does not search PATH.
        std::vector<std::string> scoped{SystemdRunPath(), "--user", "--scope", "--quiet", "--collect", "--unit=" + unit,
            "--property=OOMPolicy=continue"};
        if (scope.memoryMax > 0)
        {
            scoped.push_back("--property=MemoryMax=" + std::to_string(scope.memoryMax));
            scoped.push_back("--property=MemorySwapMax=" + std::to_string(scope.memoryMax / SwapShare));
        }
        scoped.push_back("--");
        scoped.insert(scoped.end(), argv.begin(), argv.end());
        return scoped;
    }

    GenJobScope MakeJobScope(bool wanted, std::string_view setting)
    {
        GenJobScope scope;
        scope.use = wanted && UserScopesWork();
        if (!scope.use)
        {
            return scope;
        }
        g_autofree char* meminfo = nullptr;
        gsize length = 0;
        const uint64_t total = g_file_get_contents("/proc/meminfo", &meminfo, &length, nullptr) ? MemTotalBytes(std::string_view(meminfo, length)) : 0;
        std::optional<uint64_t> cap = JobMemoryMax(setting, total);
        if (!cap)
        {
            std::cerr << "gen-memory-max=" << setting << " is not a size (96G, 512M, 80%, auto or off); using auto" << std::endl;
            cap = JobMemoryMax("auto", total);
        }
        scope.memoryMax = cap.value_or(0);
        return scope;
    }

    bool UserScopesWork()
    {
        static std::once_flag asked;
        static bool works = false;
        std::call_once(asked, [] {
#ifdef _WIN32
            works = false;
#else
            g_autofree char* program = g_find_program_in_path("systemd-run");
            if (program == nullptr)
            {
                return;
            }
            const char* argv[] = {"systemd-run", "--user", "--scope", "--quiet", "--collect", "--property=OOMPolicy=continue",
                "--property=MemoryMax=1073741824", "--", "true", nullptr};
            int status = -1;
            g_autoptr(GError) error = nullptr;
            const gboolean ran = g_spawn_sync(nullptr, const_cast<char**>(argv), nullptr,
                static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL), nullptr, nullptr,
                nullptr, nullptr, &status, &error);
            works = ran && g_spawn_check_wait_status(status, nullptr);
#endif
        });
        return works;
    }

    std::optional<JobOomReport> ParseJobOomReport(std::string_view text)
    {
        const std::string line = Trim(text);
        const size_t first = line.find(' ');
        const size_t second = first == std::string::npos ? std::string::npos : line.find(' ', first + 1);
        if (second == std::string::npos)
        {
            return std::nullopt;
        }
        const std::optional<uint64_t> kills = Whole(std::string_view(line).substr(0, first));
        const std::optional<uint64_t> peak = Whole(std::string_view(line).substr(first + 1, second - first - 1));
        const std::string_view limit = std::string_view(line).substr(second + 1);
        const std::optional<uint64_t> cap = limit == "max" ? std::optional<uint64_t>(0) : Whole(limit);
        if (!kills || *kills == 0 || !peak || !cap)
        {
            return std::nullopt;
        }
        return JobOomReport{*kills, *peak, *cap};
    }

    std::string DescribeJobOom(const JobOomReport& report)
    {
        std::string text = "Killed: out of memory";
        if (report.peakBytes > 0 && report.limitBytes > 0)
        {
            text += " (it reached " + Gigabytes(report.peakBytes) + " of the " + Gigabytes(report.limitBytes) + " a job may use)";
        }
        else if (report.peakBytes > 0)
        {
            text += " (it reached " + Gigabytes(report.peakBytes) + ")";
        }
        return text + ".";
    }

    std::string JobOomBefore()
    {
        // The job is the kernel's first choice when memory runs out, before Gibson
        // and the desktop: anyone may raise their own score, and children inherit it.
        return "echo 500 > /proc/self/oom_score_adj 2>/dev/null\n"
               "oomcg=$(sed -n 's/^0:://p' /proc/self/cgroup 2>/dev/null)\n"
               "oomev=\"/sys/fs/cgroup$oomcg/memory.events\"\n"
               "oomk0=$(sed -n 's/^oom_kill //p' \"$oomev\" 2>/dev/null)\n";
    }

    std::string JobOomAfter()
    {
        return "oomk1=$(sed -n 's/^oom_kill //p' \"$oomev\" 2>/dev/null)\n"
               "if [ -n \"$oomcg\" ] && [ \"${oomk1:-0}\" -gt \"${oomk0:-0}\" ]; then\n"
               "  oomr=\"$((oomk1 - ${oomk0:-0})) $(cat \"/sys/fs/cgroup$oomcg/memory.peak\" 2>/dev/null || echo 0)"
               " $(cat \"/sys/fs/cgroup$oomcg/memory.max\" 2>/dev/null || echo max)\"\n"
               "  if [ \"$oomto\" = - ]; then echo \"OOM $oomr\" >&4; else echo \"$oomr\" > \"$oomto\"; fi\n"
               "fi\n";
    }

    std::vector<std::string> OomWatchedArgv(const std::vector<std::string>& argv)
    {
#ifdef _WIN32
        // No cgroups, and no sh to measure with.
        return argv;
#endif
        // The trap keeps the shell through the TERM sent to the whole group, so
        // it still reports and passes the code on (sh runs a trap only once the
        // foreground worker has ended); the worker gets TERM itself, with the
        // default action: a trapped signal is not inherited.
        const std::string script = "trap 'stopping=1' TERM INT HUP\n" + JobOomBefore() +
                                   "oomto=-\n"
                                   "\"$@\"\n"
                                   "code=$?\n" +
                                   JobOomAfter() + "exit \"$code\"\n";
        std::vector<std::string> watched{"/bin/sh", "-c", script, "gibson-oom"};
        watched.insert(watched.end(), argv.begin(), argv.end());
        return watched;
    }

    std::optional<JobOomReport> ParseJobOomLine(std::string_view line)
    {
        if (line.substr(0, 4) != OomPrefix)
        {
            return std::nullopt;
        }
        return ParseJobOomReport(line.substr(4));
    }
}
