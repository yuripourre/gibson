#pragma once

// Live images of other apps' windows, which on Wayland only the compositor can
// give: one Mutter ScreenCast session per window (org.gnome.Mutter.ScreenCast,
// the backend of the desktop portal, without its picker), delivered by PipeWire.
//
// Frames arrive on PipeWire's thread, are scaled down there and handed to the
// main thread, newest only. Mutter sends a frame only when the window changed,
// at most MaxFramesPerSecond, so a still window costs nothing. It also ends the
// sessions of a client that exits, so a crash leaves nothing running.
//
// On Windows (win/WindowStreams.cpp) one worker thread takes each wanted
// window's picture itself (PrintWindow), quickly while it changes and less and
// less often while it does not, and hands over only pictures that changed.

#include "Thumbs.h"

#include <gio/gio.h>
#include <glib.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

#ifndef _WIN32
struct pw_context;
struct pw_core;
struct pw_thread_loop;
#endif

namespace Gibson
{
    class WindowStreams
    {
    public:
        // `frame` and `ended` run on the main thread. A stream that ended by
        // itself (its window closed, or capture failed) is not tried again
        // until its window has stopped being wanted.
        using FrameHandler = std::function<void(uint64_t id, std::shared_ptr<ThumbImage> image)>;
        using EndedHandler = std::function<void(uint64_t id)>;

        // Frames are averaged down to at most `maxPixels` on their longest side.
        WindowStreams(FrameHandler frame, EndedHandler ended, int maxPixels = MaxPreviewPixels);
        ~WindowStreams();
        WindowStreams(const WindowStreams&) = delete;
        WindowStreams& operator=(const WindowStreams&) = delete;

        // Opens and closes streams so that exactly `ids` are live. PipeWire's
        // thread only runs while there are some.
        void SetWanted(const std::vector<uint64_t>& ids);

        struct Stream;
        int MaxPixels() const { return m_maxPixels; }

    private:
        void Open(uint64_t id);
        void Close(const std::shared_ptr<Stream>& stream);
        void OnStreamReady(const std::shared_ptr<Stream>& stream, uint32_t node);
        void OnStreamGone(uint64_t id);
        bool StartPipeWire();
        void StopPipeWire();
        // PipeWire's thread: hands over to the main thread.
        void Deliver(uint64_t id, std::shared_ptr<ThumbImage> image);
        void DeliverEnded(uint64_t id);
        void ScheduleDrain();
        void Drain();

        FrameHandler m_frame;
        EndedHandler m_ended;
        int m_maxPixels;
        std::map<uint64_t, std::shared_ptr<Stream>> m_streams;
        // Ended by themselves, and still wanted.
        std::set<uint64_t> m_gone;

#ifdef _WIN32
        struct Capture;
        std::unique_ptr<Capture> m_capture;
#else
        GDBusConnection* m_bus{};
        pw_thread_loop* m_loop{};
        pw_context* m_context{};
        pw_core* m_core{};
#endif

        // Between PipeWire's thread and the main one.
        std::mutex m_mutex;
        std::map<uint64_t, std::shared_ptr<ThumbImage>> m_latest;
        std::set<uint64_t> m_endedIds;
        guint m_drain{};
    };
}
