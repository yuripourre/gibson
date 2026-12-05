#include "Show.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#ifndef _WIN32
#include <gio/gunixsocketaddress.h>
#endif

#ifdef _WIN32
#include "WinPort.h"
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <algorithm>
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
        constexpr int ShowControlTimeoutSeconds = 2;
        constexpr const char* ShowOsdBrief = "1";
        constexpr const char* ShowOsdProgress = "3";
        constexpr const char* ShowIpcName = "gibson-show.sock";
        // VLC: 4 is a subtitle file whose name matches the movie exactly. A negative image duration never advances.
        // Track 0 is the first subtitle stream inside the file. "any" takes it even when the language is not the preferred one.
        constexpr int VlcExactSubtitle = 4;
        constexpr int VlcFirstSubtitle = 0;
        constexpr const char* VlcAnyLanguage = "any";
        constexpr const char* VlcUnlimitedImage = "-1";
        constexpr const char* VlcNotifyNever = "0";
        constexpr const char* SubtitleExtensions[] = {".srt", ".vtt", ".ass", ".ssa"};

        std::string ShowIpcPath()
        {
#ifdef _WIN32
            return "\\\\.\\pipe\\gibson-show";
#else
            g_autofree char* path = g_build_filename(g_get_user_runtime_dir(), ShowIpcName, nullptr);
            return path;
#endif
        }

        bool WriteShowIpc(const std::string& path, const std::string& line)
        {
#ifdef _WIN32
            (void)path;
            (void)line;
            return false;
#else
            g_autoptr(GSocketClient) client = g_socket_client_new();
            g_socket_client_set_timeout(client, ShowControlTimeoutSeconds);
            g_autoptr(GSocketAddress) address = g_unix_socket_address_new(path.c_str());
            g_autoptr(GError) error = nullptr;
            g_autoptr(GSocketConnection) connection = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(address), nullptr, &error);
            if (connection == nullptr)
            {
                return false;
            }
            GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
            gsize written = 0;
            return g_output_stream_write_all(out, line.data(), line.size(), &written, nullptr, nullptr) != 0;
#endif
        }

        std::string MimeOfPath(const std::string& path)
        {
            gboolean uncertain = FALSE;
            g_autofree char* type = g_content_type_guess(path.c_str(), nullptr, 0, &uncertain);
            g_autofree char* mime = type != nullptr ? g_content_type_get_mime_type(type) : nullptr;
            return mime != nullptr ? mime : std::string();
        }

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

    bool IsShowSubtitle(std::string_view name)
    {
        const size_t slash = name.find_last_of("/\\");
        const std::string_view base = slash == std::string_view::npos ? name : name.substr(slash + 1);
        const size_t dot = base.find_last_of('.');
        if (dot == std::string_view::npos)
        {
            return false;
        }
        const std::string extension(base.substr(dot));
        for (const char* known : SubtitleExtensions)
        {
            if (g_ascii_strcasecmp(extension.c_str(), known) == 0)
            {
                return true;
            }
        }
        return false;
    }

    ShowPlayerKind FindShowPlayer()
    {
        g_autofree char* mpv = g_find_program_in_path("mpv");
        if (mpv != nullptr)
        {
            return ShowPlayerKind::Mpv;
        }
        g_autofree char* vlc = g_find_program_in_path("cvlc");
        if (vlc != nullptr)
        {
            return ShowPlayerKind::Vlc;
        }
        g_autofree char* ffplay = g_find_program_in_path("ffplay");
        if (ffplay != nullptr)
        {
            return ShowPlayerKind::Ffplay;
        }
        return ShowPlayerKind::None;
    }

    std::vector<std::string> ShowArgv(ShowPlayerKind kind, const std::vector<std::string>& files, bool imagesOnly, const std::string& ipc)
    {
        if (files.empty() || kind == ShowPlayerKind::None)
        {
            return {};
        }
        std::vector<std::string> argv;
        switch (kind)
        {
        case ShowPlayerKind::Mpv:
            // The bar and the clock stay available. Subtitles show even when none is marked as the default.
            argv = {"mpv", "--fullscreen", "--force-window=immediate", "--really-quiet", "--osc=yes", "--osd-level="};
            argv.back() += imagesOnly ? ShowOsdBrief : ShowOsdProgress;
            // sid=auto takes a track stored in the file, including when the audio language matches it.
            argv.insert(argv.end(), {"--sid=auto", "--subs-fallback=yes", "--sub-auto=fuzzy", "--sub-visibility=yes", "--subs-with-matching-audio=yes"});
            if (!ipc.empty())
            {
                argv.push_back(std::string("--input-ipc-server=") + ipc);
            }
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
            // Its own window, so a VLC the user already has open is left alone.
            // The fullscreen bar is the progress. A subtitle stored in the video, or a matching file beside it, is shown.
            argv = {"vlc", "--fullscreen", "--play-and-exit", "--no-one-instance", "--no-one-instance-when-started-from-file",
                "--no-video-title-show", "--no-qt-privacy-ask", "--no-qt-error-dialogs", "--qt-fs-controller", "--qt-notification="};
            argv.back() += VlcNotifyNever;
            argv.insert(argv.end(), {"--sub-autodetect-file", std::string("--sub-autodetect-fuzzy=") + std::to_string(VlcExactSubtitle),
                                std::string("--sub-language=") + VlcAnyLanguage, std::string("--sub-track=") + std::to_string(VlcFirstSubtitle), "--extraintf=oldrc"});
            if (!ipc.empty())
            {
                argv.push_back(std::string("--rc-unix=") + ipc);
            }
            if (imagesOnly)
            {
                argv.push_back(std::string("--image-duration=") + VlcUnlimitedImage);
            }
            break;
        case ShowPlayerKind::None:
            return {};
        }
        argv.insert(argv.end(), files.begin(), files.end());
        return argv;
    }

    namespace
    {
        constexpr std::string_view SeekCommand = "seek:";
        constexpr int SeekBase = 10;
        // Long enough for a film, short enough that a bad command cannot run away.
        constexpr int MaxSeekSeconds = 100 * 60 * 60;

        std::optional<int> AbsoluteSeek(std::string_view command)
        {
            if (!command.starts_with(SeekCommand))
            {
                return std::nullopt;
            }
            const std::string_view digits = command.substr(SeekCommand.size());
            if (digits.empty())
            {
                return std::nullopt;
            }
            int seconds = 0;
            for (const char digit : digits)
            {
                if (digit < '0' || digit > '9')
                {
                    return std::nullopt;
                }
                const int value = digit - '0';
                if (seconds > (MaxSeekSeconds - value) / SeekBase)
                {
                    return std::nullopt;
                }
                seconds = seconds * SeekBase + value;
            }
            return seconds;
        }
    }

    std::optional<std::string> ShowControlLine(std::string_view command)
    {
        if (const auto at = AbsoluteSeek(command))
        {
            return "{\"command\":[\"seek\"," + std::to_string(*at) + ",\"absolute\"]}\n";
        }
        if (command == "pause")
        {
            return "{\"command\":[\"cycle\",\"pause\"]}\n";
        }
        if (command == "next")
        {
            return "{\"command\":[\"playlist-next\"]}\n";
        }
        if (command == "previous")
        {
            return "{\"command\":[\"playlist-prev\"]}\n";
        }
        if (command == "forward")
        {
            return "{\"command\":[\"seek\"," + std::to_string(ShowSeekSeconds) + ",\"relative\"]}\n";
        }
        if (command == "back")
        {
            return "{\"command\":[\"seek\",-" + std::to_string(ShowSeekSeconds) + ",\"relative\"]}\n";
        }
        if (command == "subtitles")
        {
            return "{\"command\":[\"cycle\",\"sub-visibility\"]}\n";
        }
        return std::nullopt;
    }

    std::optional<std::string> ShowVlcControlLine(std::string_view command)
    {
        if (const auto at = AbsoluteSeek(command))
        {
            return "seek " + std::to_string(*at) + "\n";
        }
        if (command == "pause")
        {
            return "pause\n";
        }
        if (command == "next")
        {
            return "next\n";
        }
        if (command == "previous")
        {
            return "prev\n";
        }
        if (command == "forward")
        {
            return "seek +" + std::to_string(ShowSeekSeconds) + "\n";
        }
        if (command == "back")
        {
            return "seek -" + std::to_string(ShowSeekSeconds) + "\n";
        }
        if (command == "subtitles")
        {
            return "key subtitle-toggle\n";
        }
        return std::nullopt;
    }

    std::vector<std::string> ShowWithSidecars(const std::vector<std::string>& paths)
    {
        std::vector<std::string> all = paths;
        const auto known = [&](const std::string& path) { return std::find(all.begin(), all.end(), path) != all.end(); };
        for (const std::string& path : paths)
        {
            if (IsShowSubtitle(path) || !MimeOfPath(path).starts_with("video/"))
            {
                continue;
            }
            g_autofree char* base = g_path_get_basename(path.c_str());
            const std::string name = base;
            const size_t dot = name.find_last_of('.');
            if (dot == std::string::npos)
            {
                continue;
            }
            g_autofree char* directory = g_path_get_dirname(path.c_str());
            const std::string stem = name.substr(0, dot);
            for (const char* extension : SubtitleExtensions)
            {
                g_autofree char* sibling = g_build_filename(directory, (stem + extension).c_str(), nullptr);
                if (!known(sibling) && g_file_test(sibling, G_FILE_TEST_IS_REGULAR) != 0)
                {
                    all.emplace_back(sibling);
                }
            }
        }
        return all;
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
        m_ipc.clear();
        m_kind = ShowPlayerKind::None;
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
        m_ipc.clear();
        m_kind = ShowPlayerKind::None;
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
                m_ipc.clear();
                m_kind = ShowPlayerKind::None;
            }
            std::vector<std::string> media;
            for (const std::string& file : files)
            {
                if (!IsShowSubtitle(file))
                {
                    media.push_back(file);
                }
            }
            const ShowPlayerKind kind = FindShowPlayer();
            std::string ipc;
            if (kind == ShowPlayerKind::Mpv || kind == ShowPlayerKind::Vlc)
            {
                ipc = ShowIpcPath();
                g_unlink(ipc.c_str());
            }
            const std::vector<std::string> argv = ShowArgv(kind, media, imagesOnly, ipc);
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
            m_kind = kind;
            m_ipc = std::move(ipc);
            g_autofree char* folder = g_path_get_dirname(media.front().c_str());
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
            m_kind = ShowPlayerKind::None;
            if (!m_ipc.empty())
            {
                g_unlink(m_ipc.c_str());
            }
            m_ipc.clear();
        }
        RemoveFiles(folder);
        return {};
    }

    std::string ShowStage::Control(const std::string& fingerprint, const std::string& command)
    {
        std::string ipc;
        ShowPlayerKind kind = ShowPlayerKind::None;
        {
            std::lock_guard lock(m_mutex);
            if (!Running() || m_starter != fingerprint)
            {
                return ShowStopNone;
            }
            if (m_ipc.empty() || (m_kind != ShowPlayerKind::Mpv && m_kind != ShowPlayerKind::Vlc))
            {
                return ShowCannotControl;
            }
            ipc = m_ipc;
            kind = m_kind;
        }
        const std::optional<std::string> line = kind == ShowPlayerKind::Vlc ? ShowVlcControlLine(command) : ShowControlLine(command);
        if (!line)
        {
            return ShowCannotControl;
        }
        return WriteShowIpc(ipc, *line) ? std::string() : ShowCannotControl;
    }
}
