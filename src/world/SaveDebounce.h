#pragma once

// Runs a save a moment after the last change, so a burst of changes is one
// write; and once more, on the way out, if one was waiting.

#include <glib.h>

#include <functional>

namespace Gibson
{
    class SaveDebounce
    {
    public:
        explicit SaveDebounce(std::function<void()> save, guint delayMs = DefaultDelayMs)
            : m_save{std::move(save)}
            , m_delayMs{delayMs}
        {
        }
        ~SaveDebounce();
        SaveDebounce(const SaveDebounce&) = delete;
        SaveDebounce& operator=(const SaveDebounce&) = delete;

        // A change was made: save soon.
        void Touch();
        // Saves now if a save is waiting.
        void Flush();

        static constexpr guint DefaultDelayMs = 400;

    private:
        static gboolean OnTimer(gpointer data);

        std::function<void()> m_save;
        guint m_delayMs;
        guint m_timer{};
    };
}
