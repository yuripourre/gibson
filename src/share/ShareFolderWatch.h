#pragma once

// Notices the shared folder changing and keeps its generation number, which
// paired computers compare to know their view is out of date.

#include <gio/gio.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace Gibson
{
    constexpr unsigned GenerationDebounceMs = 300;

    class ShareFolderWatch
    {
    public:
        // `bumped` runs on the main thread with the new generation.
        explicit ShareFolderWatch(std::function<void(uint32_t)> bumped)
            : m_bumped{std::move(bumped)}
        {
        }
        ~ShareFolderWatch();
        ShareFolderWatch(const ShareFolderWatch&) = delete;
        ShareFolderWatch& operator=(const ShareFolderWatch&) = delete;

        void Start(const std::string& folder);
        // Main thread: something changed the folder, so move to a new generation.
        void Bump();
        // Any thread.
        uint32_t Generation() const { return m_generation; }

    private:
        std::function<void(uint32_t)> m_bumped;
        GFileMonitor* m_monitor{};
        guint m_timer{};
        std::atomic<uint32_t> m_generation{1};
    };
}
