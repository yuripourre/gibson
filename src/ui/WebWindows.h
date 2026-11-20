#pragma once

// The terminal windows of this desktop, for the browser page to look at (view
// only): their list from the shell, and a JPEG of each one somebody is
// looking at, taken through a window stream of its own (full size enough to
// read text, unlike the landscape's thumbnails). Not on Windows.

#include "OpenWindows.h"
#include "WebWindowFeed.h"
#include "WindowStreams.h"

#include <glib.h>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>

namespace Gibson
{
    class WebWindows : public WebWindowFeed
    {
    public:
        WebWindows();
        ~WebWindows() override;
        WebWindows(const WebWindows&) = delete;
        WebWindows& operator=(const WebWindows&) = delete;

        // Main thread: the shell's open windows; only the terminals are kept.
        void SetWindows(const std::vector<OpenWindow>& windows);

        // Server threads.
        std::vector<WebWindowInfo> Windows() override;
        std::optional<WebFrame> Frame(uint64_t id) override;

    private:
        struct Entry
        {
            WebWindowInfo info;
            // Under m_mutex.
            std::string jpeg;
            uint64_t seq{};
            int64_t lastAsked{};
        };

        static gboolean OnTimer(gpointer data);
        // Main thread: streams exactly the windows asked for lately.
        void Sync();
        void OnFrame(uint64_t id, std::shared_ptr<ThumbImage> image);
        void OnEnded(uint64_t id);

        // Asks the main thread to Sync soon, from a server thread.
        void WakeSoon();

        std::mutex m_mutex;
        std::map<uint64_t, Entry> m_entries;
        // Read by a wake-up that may outlive this object.
        std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
        guint m_timer{};
        WindowStreams m_streams;
    };
}
