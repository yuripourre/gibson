#pragma once

// Opening a picture or a video fullscreen on this computer, for a paired one
// that dropped it on the screen. The player is whatever is installed (mpv,
// then VLC, then ffplay). Nothing here is shown unless remote commands are
// on and this process has a display.

#include <glib.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // One file, and one drop. A movie is allowed to be large; a drop is not a library.
    constexpr uint64_t ShowGibibyte = 1024ull * 1024ull * 1024ull;
    constexpr uint64_t MaxShowFileBytes = 8 * ShowGibibyte;
    constexpr uint64_t MaxShowFiles = 64;

    constexpr const char* ShowNoDisplay = "No display on that computer.";
    constexpr const char* ShowNoPlayer = "No player on that computer.";
    constexpr const char* ShowStopNone = "Nothing of yours is showing.";
    constexpr const char* ShowNothing = "Nothing to show.";
    constexpr const char* ShowTooMany = "Too many files.";
    constexpr const char* ShowCannotControl = "That player cannot be controlled.";
    // How far Forward and Back jump, in seconds.
    constexpr int ShowSeekSeconds = 10;

    // This process can put a window on a screen (a desktop session). Headless has none.
    bool HasShowDisplay();

    // image/* or video/*, as a mime type.
    bool IsShowMime(std::string_view mime);
    // A subtitle file that belongs beside a video: .srt, .vtt, .ass, .ssa.
    bool IsShowSubtitle(std::string_view name);

    enum class ShowPlayerKind
    {
        None,
        Mpv,
        Ffplay,
        Vlc,
    };

    // The first of mpv, cvlc and ffplay that is on PATH. VLC comes before ffplay:
    // it plays the whole drop, shows the time bar, and takes pause, skip and subtitle commands.
    ShowPlayerKind FindShowPlayer();

    // The argv that opens `files` fullscreen, or empty when there is no player or no files.
    // Photos stay up until the next one is asked for.
    // A video shows its progress and its subtitles. `ipc`, when set, is the player's control socket
    // (mpv's JSON socket, or VLC's remote-control socket). ffplay shows the first file; it takes one.
    std::vector<std::string> ShowArgv(ShowPlayerKind kind, const std::vector<std::string>& files, bool imagesOnly, const std::string& ipc = {});

    // One command for the player's socket, or none when `command` is not one of ours.
    // pause, next, previous, forward, back, subtitles, or seek:<seconds> (from the start).
    std::optional<std::string> ShowControlLine(std::string_view command);
    std::optional<std::string> ShowVlcControlLine(std::string_view command);

    // `paths` plus a subtitle that sits beside a video and was not already included (movie.mp4 and movie.srt).
    std::vector<std::string> ShowWithSidecars(const std::vector<std::string>& paths);

    // Why a SHOW <count> is refused before any bytes move, or none.
    std::optional<std::string> ShowRequestError(uint64_t count, bool hasDisplay, ShowPlayerKind player);

    // Why `asker` may not stop the showing `starter` began. Empty starter: nothing is up.
    // Nullopt when `asker` is the one who started it.
    std::optional<std::string> ShowStopRefusal(const std::string& starter, const std::string& asker);

    // The folder a sender's files are written under: ~/.cache/gibson/show/<sender>/.
    std::string ShowFolder(const std::string& sender);
    // Creates that folder and removes whatever a previous showing left in it.
    bool PrepareShowFolder(const std::string& folder);

    // The one showing on this computer. A new one replaces it. Stop only works
    // for the paired computer that started the one that is up.
    class ShowStage
    {
    public:
        using Started = std::function<void(const std::string& fingerprint, const std::string& summary)>;

        ShowStage() = default;
        ~ShowStage();
        ShowStage(const ShowStage&) = delete;
        ShowStage& operator=(const ShowStage&) = delete;

        void SetStarted(Started started);

        // The player that is up, if any, is stopped. Called before its files are replaced.
        void StopPlayer();

        // Starts `files` for `fingerprint`. Empty on success, otherwise why the player did not start.
        std::string Play(const std::string& fingerprint, const std::vector<std::string>& files, bool imagesOnly, const std::string& summary);

        // Stops the showing `fingerprint` started, and removes its files. ShowStopNone when it is not theirs
        // (or it has already ended).
        std::string Stop(const std::string& fingerprint);

        // pause, next, previous, forward, back, or subtitles, for the showing `fingerprint` started.
        // ShowStopNone when it is not theirs. ShowCannotControl when this player has no control socket.
        std::string Control(const std::string& fingerprint, const std::string& command);

    private:
        // The player is still up. A dead one is forgotten. The caller holds m_mutex.
        bool Running();

        std::mutex m_mutex;
        Started m_started;
        // 0 when nothing was started, or it has been reaped.
        GPid m_pid{};
        std::string m_starter;
        std::string m_folder;
        // The player's control socket. Empty when the player has none.
        std::string m_ipc;
        ShowPlayerKind m_kind = ShowPlayerKind::None;
    };
}
