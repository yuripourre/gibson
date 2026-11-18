#pragma once

#include <gio/gio.h>

#include <functional>

namespace Gibson
{
    // Whether the desktop prefers a dark theme, and a call when that changes.
    // Dark when the setting is missing.
    class ThemeWatch
    {
    public:
        // `changed` gets the new answer.
        explicit ThemeWatch(std::function<void(bool dark)> changed);
        ~ThemeWatch();
        ThemeWatch(const ThemeWatch&) = delete;
        ThemeWatch& operator=(const ThemeWatch&) = delete;

        bool IsDark() const;

    private:
        static void OnChanged(GSettings* settings, const char* key, gpointer data);

        GSettings* m_settings{};
        std::function<void(bool)> m_changed;
        guint m_watch{};
        bool m_dark{true};
    };
}
