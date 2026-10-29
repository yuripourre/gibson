#include "FrameLoop.h"

#include "Highlights.h"
#include "LiveMarks.h"
#include "Signs.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // The landscape's clock is rebased every hour to keep float precision.
        constexpr double ClockSpan = 3600;
    }

    FrameLoop::FrameLoop(AppContext& app)
        : m_app{app}
        , m_clockStart{g_get_monotonic_time()}
    {
    }

    FrameLoop::~FrameLoop()
    {
        Stop();
    }

    void FrameLoop::Stop()
    {
        if (m_tick)
        {
            if (m_app.window)
            {
                gtk_widget_remove_tick_callback(m_app.window->Area(), m_tick);
            }
            m_tick = 0;
        }
        if (m_ambientTimer)
        {
            g_source_remove(m_ambientTimer);
            m_ambientTimer = 0;
        }
    }

    void FrameLoop::Capture(const std::string& path)
    {
        m_capturePath = path;
        m_app.window->QueueRender();
    }

    void FrameLoop::Invalidate()
    {
        if (!m_app.paused && m_app.window)
        {
            m_app.window->QueueRender();
        }
    }

    void FrameLoop::Animate()
    {
        if (m_app.paused || m_tick || !m_app.window)
        {
            return;
        }
        m_lastFrameTime = 0;
        m_tick = gtk_widget_add_tick_callback(m_app.window->Area(), &FrameLoop::OnTick, this, nullptr);
    }

    gboolean FrameLoop::OnTick(GtkWidget*, GdkFrameClock* clock, gpointer data)
    {
        auto* self = static_cast<FrameLoop*>(data);
        const gint64 now = gdk_frame_clock_get_frame_time(clock);
        const float seconds = self->m_lastFrameTime ? std::min(0.05f, (now - self->m_lastFrameTime) / 1e6f) : 1 / 60.0f;
        self->m_lastFrameTime = now;

        const bool cameraMoving = self->m_app.camera.Step(seconds);
        const bool sceneMoving = self->m_app.scene.Step(seconds, self->m_app.renderer);
        self->Invalidate();
        if (!cameraMoving && !sceneMoving)
        {
            // Settled: stop ticking until the next change.
            self->m_tick = 0;
            return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
    }

    // The landscape's water, pulses and heartbeats run on a capped timer of
    // their own, and only while something is actually moving.
    void FrameLoop::Ambient()
    {
        if (m_app.paused || m_ambientTimer || !m_app.window)
        {
            return;
        }
        m_ambientInterval = m_app.landscape.FrameIntervalMs(Clock());
        m_ambientTimer = g_timeout_add(m_ambientInterval, &FrameLoop::OnAmbient, this);
    }

    gboolean FrameLoop::OnAmbient(gpointer data)
    {
        auto* self = static_cast<FrameLoop*>(data);
        const float now = self->Clock();
        const bool more = self->m_app.landscape.Step(now, self->m_app.renderer);
        self->m_app.marks->SyncLandLabels();
        self->Invalidate();
        if (!more || self->m_app.landscape.FrameIntervalMs(now) != self->m_ambientInterval)
        {
            // Stop, or start again at the new pace.
            self->m_ambientTimer = 0;
            if (more)
            {
                self->Ambient();
            }
            return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
    }

    float FrameLoop::Clock()
    {
        double seconds = (g_get_monotonic_time() - m_clockStart) / 1e6;
        if (seconds > ClockSpan)
        {
            // Floats lose precision as the clock grows; shift everything back.
            m_clockStart += static_cast<gint64>(ClockSpan * 1e6);
            m_app.landscape.Rebase(static_cast<float>(ClockSpan));
            seconds -= ClockSpan;
        }
        return static_cast<float>(seconds);
    }

    Mat4 FrameLoop::ViewProjection() const
    {
        const float aspect = static_cast<float>(std::max(1, m_app.window->Width())) / std::max(1, m_app.window->Height());
        return m_app.camera.Projection(aspect) * m_app.camera.View();
    }

    void FrameLoop::Render(int width, int height)
    {
        if (!m_app.realized)
        {
            return;
        }
        const float aspect = static_cast<float>(width) / height;
        const Mat4 view = m_app.camera.View();
        FrameParams frame{m_app.camera.Projection(aspect) * view, m_app.camera.Position(), &PaletteFor(m_app.dark), m_app.camera.FogStart(),
            m_app.camera.FogEnd(), m_app.landscape.Horizon(), m_app.landscape.Zenith(), Clock()};
        if (!m_app.landscape.Signs().empty())
        {
            // Signs turn to the camera and make room for each other on screen;
            // the view's rows are the camera's right and up.
            m_app.renderer.SetLandSigns(LayoutSigns(m_app.landscape.Signs(), frame.viewProj, frame.eye, {view.m[0], view.m[4], view.m[8]},
                {view.m[1], view.m[5], view.m[9]}));
        }
        m_app.renderer.Render(frame, width, height);
        if (!m_capturePath.empty())
        {
            m_app.renderer.Capture(m_capturePath, width, height);
            m_capturePath.clear();
        }
    }

    Ray FrameLoop::RayAt(double x, double y) const
    {
        return RayThrough(ViewProjection(), x, y, m_app.window->Width(), m_app.window->Height());
    }

    WindowPoint FrameLoop::ScreenPoint(Vec3 world) const
    {
        return ToWindow(ViewProjection().Project(world), m_app.window->Width(), m_app.window->Height());
    }
}
