#include "GpuTimer.h"

#include <iostream>

namespace Gibson
{
    void GpuTimer::Realize(bool useEs, bool enabled)
    {
        m_useEs = useEs;
        m_enabled = enabled && (!useEs || epoxy_has_gl_extension("GL_EXT_disjoint_timer_query"));
        m_pending = false;
        if (m_enabled)
        {
            glGenQueries(1, &m_query);
        }
    }

    void GpuTimer::Unrealize()
    {
        if (m_query)
        {
            glDeleteQueries(1, &m_query);
            m_query = 0;
        }
        m_enabled = false;
    }

    void GpuTimer::BeginFrame()
    {
        if (!m_enabled)
        {
            return;
        }
        Read();
        if (!m_pending)
        {
            glBeginQuery(GL_TIME_ELAPSED, m_query);
        }
        const gint64 now = g_get_monotonic_time();
        ++m_frames;
        if (now - m_framesSince >= 10 * G_USEC_PER_SEC)
        {
            if (m_framesSince)
            {
                std::cout << m_frames << " frames in the last " << (now - m_framesSince) / G_USEC_PER_SEC << " s" << std::endl;
            }
            m_frames = 0;
            m_framesSince = now;
        }
    }

    void GpuTimer::EndFrame()
    {
        if (m_enabled && !m_pending)
        {
            glEndQuery(GL_TIME_ELAPSED);
            m_pending = true;
        }
    }

    void GpuTimer::Read()
    {
        if (!m_pending)
        {
            return;
        }
        GLint available = 0;
        glGetQueryObjectiv(m_query, GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
        {
            return;
        }
        GLuint64 nanoseconds = 0;
        if (m_useEs)
        {
            glGetQueryObjectui64vEXT(m_query, GL_QUERY_RESULT, &nanoseconds);
        }
        else
        {
            glGetQueryObjectui64v(m_query, GL_QUERY_RESULT, &nanoseconds);
        }
        m_pending = false;
        m_msTotal += static_cast<double>(nanoseconds) / 1e6;
        if (++m_samples == 30)
        {
            std::cout << "gpu frame " << m_msTotal / m_samples << " ms (avg of 30), blocks " << m_blocksDrawn << "/" << m_blocksTotal
                      << std::endl;
            m_msTotal = 0;
            m_samples = 0;
        }
    }
}
