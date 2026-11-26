#include "Show.h"

#include <gio/gio.h>
#include <glib/gstdio.h>

#ifdef _WIN32
#include "WinPort.h"
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <utility>

namespace Gibson
{
    namespace
    {
        constexpr int ShowExitPolls = 20;
        constexpr gulong ShowExitPollMicros = 10 * 1000;
#ifdef _WIN32
        constexpr DWORD ShowExitWaitMs = ShowExitPolls * ShowExitPollMicros / 1000;
#endif
        constexpr int FolderMode = 0700;
        constexpr const char* ShowCacheFolder = "show";

        void EndProcess(GPid pid)
        {
            if (pid == 0)
            {
                return;
            }
#ifdef _WIN32
            TerminateProcess(pid, 1);
            WaitForSingleObject(pid, ShowExitWaitMs);
#else
            if (kill(pid, SIGTERM) == 0)
            {
                for (int waited = 0; waited < ShowExitPolls; ++waited)
                {
                    int status = 0;
                    if (waitpid(pid, &status, WNOHANG) != 0)
                    {
                        g_spawn_close_pid(pid);
                        return;
                    }
                    g_usleep(ShowExitPollMicros);
                }
                kill(pid, SIGKILL);
                waitpid(pid, nullptr, 0);
            }
            else
            {
                int status = 0;
                waitpid(pid, &status, WNOHANG);
            }
#endif
            g_spawn_close_pid(pid);
        }

        void RemoveFiles(const std::string& folder)
        {
            GDir* directory = g_dir_open(folder.c_str(), 0, nullptr);
            if (directory == nullptr)
            {
                return;
            }
            std::vector<std::string> names;
            while (const char* name = g_dir_read_name(directory))
            {
                names.emplace_back(name);
            }
            g_dir_close(directory);
            for (const std::string& name : names)
            {
                g_autofree char* path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
                if (!g_file_test(path, G_FILE_TEST_IS_DIR))
                {
                    g_unlink(path);
                }
            }
        }
    }

    bool HasShowDisplay()
    {
#ifdef _WIN32
        return true;
#else
        return g_getenv("WAYLAND_DISPLAY") != nullptr || g_getenv("DISPLAY") != nullptr;
#endif
    }

    bool IsShowMime(std::string_view mime)
    {
        return mime.starts_with("image/") || mime.starts_with("video/");
    }

    ShowPlayerKind FindShowPlayer()
    {
        g_autofree char* mpv = g_find_program_in_path("mpv");
        if (mpv != nullptr)
        {
            return ShowPlayerKind::Mpv;
        }
        g_autofree char* ffplay = g_find_program_in_path("ffplay");
        if (ffplay != nullptr)
        {
            return ShowPlayerKind::Ffplay;
        }
        g_autofree char* vlc = g_find_program_in_path("cvlc");
        if (vlc != nullptr)
        {
            return ShowPlayerKind::Vlc;
        }
        return ShowPlayerKind::None;
    }

    std::vector<std::string> ShowArgv(ShowPlayerKind kind, const std::vector<std::string>& files, bool imagesOnly)
    {
        if (files.empty() || kind == ShowPlayerKind::None)
        {
            return {};
        }
        std::vector<std::string> argv;
        switch (kind)
        {
        case ShowPlayerKind::Mpv:
            argv = {"mpv", "--fullscreen", "--force-window=immediate", "--really-quiet"};
            if (imagesOnly)
            {
                argv.emplace_back("--image-display-duration=inf");
            }
            break;
        case ShowPlayerKind::Ffplay:
            // One input. The rest of a drop waits on a player that can take a list.
            argv = {"ffplay", "-fs", files.front()};
            return argv;
        case ShowPlayerKind::Vlc:
            argv = {"cvlc", "--fullscreen", "--play-and-exit"};
            break;
        case ShowPlayerKind::None:
            return {};
        }
        argv.insert(argv.end(), files.begin(), files.end());
        return argv;
    }

    std::optional<std::string> ShowRequestError(uint64_t count, bool hasDisplay, ShowPlayerKind player)
    {
        if (!hasDisplay)
        {
            return ShowNoDisplay;
        }
        if (player == ShowPlayerKind::None)
        {
            return ShowNoPlayer;
        }
        if (count == 0)
        {
            return ShowNothing;
        }
        if (count > MaxShowFiles)
        {
            return ShowTooMany;
        }
        return std::nullopt;
    }

    std::optional<std::string> ShowStopRefusal(const std::string& starter, const std::string& asker)
    {
        if (starter.empty() || starter != asker)
        {
            return ShowStopNone;
        }
        return std::nullopt;
    }

    std::string ShowFolder(const std::string& sender)
    {
        g_autofree char* path = g_build_filename(g_get_user_cache_dir(), "gibson", ShowCacheFolder, sender.c_str(), nullptr);
        return path;
    }

    bool PrepareShowFolder(const std::string& folder)
    {
        if (g_mkdir_with_parents(folder.c_str(), FolderMode) != 0 && !g_file_test(folder.c_str(), G_FILE_TEST_IS_DIR))
        {
            return false;
        }
        RemoveFiles(folder);
        return g_file_test(folder.c_str(), G_FILE_TEST_IS_DIR) != 0;
    }

    ShowStage::~ShowStage()
    {
        std::lock_guard lock(m_mutex);
        if (m_pid != 0)
        {
            EndProcess(m_pid);
            m_pid = 0;
        }
    }

    void ShowStage::SetStarted(Started started)
    {
        std::lock_guard lock(m_mutex);
        m_started = std::move(started);
    }

    bool ShowStage::Running()
    {
        if (m_pid == 0)
        {
            return false;
        }
#ifdef _WIN32
        const bool alive = WaitForSingleObject(m_pid, 0) == WAIT_TIMEOUT;
#else
        int status = 0;
        const bool alive = waitpid(m_pid, &status, WNOHANG) == 0;
#endif
        if (alive)
        {
            return true;
        }
        g_spawn_close_pid(m_pid);
        m_pid = 0;
        m_starter.clear();
        m_folder.clear();
        return false;
    }

    void ShowStage::StopPlayer()
    {
        std::lock_guard lock(m_mutex);
        if (!Running())
        {
            return;
        }
        EndProcess(m_pid);
        m_pid = 0;
        m_starter.clear();
        m_folder.clear();
    }

    std::string ShowStage::Play(const std::string& fingerprint, const std::vector<std::string>& files, bool imagesOnly, const std::string& summary)
    {
        Started started;
        {
            std::lock_guard lock(m_mutex);
            if (Running())
            {
                EndProcess(m_pid);
                m_pid = 0;
                m_starter.clear();
                m_folder.clear();
            }
            const std::vector<std::string> argv = ShowArgv(FindShowPlayer(), files, imagesOnly);
            if (argv.empty())
            {
                return ShowNoPlayer;
            }
            std::vector<char*> args;
            args.reserve(argv.size() + 1);
            for (const std::string& arg : argv)
            {
                args.push_back(const_cast<char*>(arg.c_str()));
            }
            args.push_back(nullptr);
            GPid pid = 0;
            g_autoptr(GError) error = nullptr;
            const GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL |
                G_SPAWN_STDERR_TO_DEV_NULL);
            if (!g_spawn_async(nullptr, args.data(), nullptr, flags, nullptr, nullptr, &pid, &error) || pid == 0)
            {
                return ShowNoPlayer;
            }
            m_pid = pid;
            m_starter = fingerprint;
            g_autofree char* folder = g_path_get_dirname(files.front().c_str());
            m_folder = folder;
            started = m_started;
        }
        if (started)
        {
            started(fingerprint, summary);
        }
        return {};
    }

    std::string ShowStage::Stop(const std::string& fingerprint)
    {
        std::string folder;
        {
            std::lock_guard lock(m_mutex);
            if (!Running() || m_starter != fingerprint)
            {
                return ShowStopNone;
            }
            EndProcess(m_pid);
            m_pid = 0;
            folder = std::move(m_folder);
            m_starter.clear();
        }
        RemoveFiles(folder);
        return {};
    }
}
