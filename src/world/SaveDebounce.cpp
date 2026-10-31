#include "SaveDebounce.h"

namespace Gibson
{
    SaveDebounce::~SaveDebounce()
    {
        Flush();
    }

    void SaveDebounce::Touch()
    {
        if (m_timer != 0)
        {
            g_source_remove(m_timer);
        }
        m_timer = g_timeout_add(m_delayMs, &SaveDebounce::OnTimer, this);
    }

    void SaveDebounce::Flush()
    {
        if (m_timer == 0)
        {
            return;
        }
        g_source_remove(m_timer);
        m_timer = 0;
        m_save();
    }

    gboolean SaveDebounce::OnTimer(gpointer data)
    {
        auto* self = static_cast<SaveDebounce*>(data);
        self->m_timer = 0;
        self->m_save();
        return G_SOURCE_REMOVE;
    }
}
