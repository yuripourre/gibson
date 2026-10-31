#include "ThemeWatch.h"

#include <string>

namespace Gibson
{
    namespace
    {
        constexpr const char* InterfaceSchema = "org.gnome.desktop.interface";
        constexpr const char* SchemeKey = "color-scheme";
        constexpr const char* LightScheme = "prefer-light";
        constexpr const char* DefaultScheme = "default";
    }

    ThemeWatch::ThemeWatch(std::function<void(bool)> changed)
        : m_changed{std::move(changed)}
    {
        GSettingsSchemaSource* source = g_settings_schema_source_get_default();
        if (source == nullptr)
        {
            return;
        }
        if (g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, InterfaceSchema, TRUE))
        {
            if (g_settings_schema_has_key(schema, SchemeKey))
            {
                m_settings = g_settings_new(InterfaceSchema);
                g_signal_connect(m_settings, (std::string{"changed::"} + SchemeKey).c_str(), G_CALLBACK(&ThemeWatch::OnChanged), this);
            }
        }
    }

    ThemeWatch::~ThemeWatch()
    {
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
            return true;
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
