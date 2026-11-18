#include "ThemeWatch.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <string>

namespace Gibson
{
    namespace
    {
        constexpr const char* InterfaceSchema = "org.gnome.desktop.interface";
        constexpr const char* SchemeKey = "color-scheme";
        constexpr const char* LightScheme = "prefer-light";
        constexpr const char* DefaultScheme = "default";
        constexpr guint ThemePollSeconds = 2;

#ifdef _WIN32
        bool WindowsAppsDark()
        {
            HKEY key = nullptr;
            DWORD light = 0;
            DWORD size = sizeof(light);
            const LSTATUS opened = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &key);
            if (opened != ERROR_SUCCESS)
            {
                return true;
            }
            const LSTATUS read = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<LPBYTE>(&light), &size);
            RegCloseKey(key);
            return read != ERROR_SUCCESS || light == 0;
        }
#endif
    }

    ThemeWatch::ThemeWatch(std::function<void(bool)> changed)
        : m_changed{std::move(changed)}
    {
        // On Windows the choice is Windows' own (Settings > Personalization >
        // Colors), even where GNOME's schema is installed with GTK: GSettings
        // there keeps its own value, which nothing in Windows changes.
#ifndef _WIN32
        GSettingsSchemaSource* source = g_settings_schema_source_get_default();
        if (source != nullptr)
        {
            if (g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, InterfaceSchema, TRUE))
            {
                if (g_settings_schema_has_key(schema, SchemeKey))
                {
                    m_settings = g_settings_new(InterfaceSchema);
                    g_signal_connect(m_settings, (std::string{"changed::"} + SchemeKey).c_str(), G_CALLBACK(&ThemeWatch::OnChanged), this);
                }
            }
        }
#else
        {
            m_dark = WindowsAppsDark();
            m_watch = g_timeout_add_seconds(ThemePollSeconds, [](gpointer data) -> gboolean {
                auto* self = static_cast<ThemeWatch*>(data);
                const bool dark = WindowsAppsDark();
                if (dark != self->m_dark && self->m_changed)
                {
                    self->m_dark = dark;
                    self->m_changed(dark);
                }
                else
                {
                    self->m_dark = dark;
                }
                return G_SOURCE_CONTINUE;
            }, this);
        }
#endif
    }

    ThemeWatch::~ThemeWatch()
    {
        if (m_watch != 0)
        {
            g_source_remove(m_watch);
        }
        if (m_settings)
        {
            g_signal_handlers_disconnect_by_data(m_settings, this);
            g_object_unref(m_settings);
        }
    }

    bool ThemeWatch::IsDark() const
    {
        if (m_settings == nullptr)
        {
            return m_dark;
        }
        g_autofree char* scheme = g_settings_get_string(m_settings, SchemeKey);
        return g_strcmp0(scheme, LightScheme) != 0 && g_strcmp0(scheme, DefaultScheme) != 0;
    }

    void ThemeWatch::OnChanged(GSettings*, const char*, gpointer data)
    {
        auto* self = static_cast<ThemeWatch*>(data);
        if (self->m_changed)
        {
            self->m_changed(self->IsDark());
        }
    }
}
