#pragma once

#include "AppContext.h"
#include "ScreenMath.h"

#include <gtk/gtk.h>

#include <string>

namespace Gibson
{
    // Frames and time. Nothing runs while idle: frames are drawn on demand,
    // the camera and scene tick only until they settle, and the landscape's
    // water, pulses and heartbeats run on a capped timer of their own, only
    // while something actually moves.
    class FrameLoop
    {
    public:
        explicit FrameLoop(AppContext& app);
        ~FrameLoop();

        // Draws one frame soon.
        void Invalidate();
        // Ticks the camera and scene every frame until both settle.
        void Animate();
        // Runs the landscape's timer while it has something moving.
        void Ambient();
        // Stops ticking and the landscape's timer (pausing).
        void Stop();

        // Seconds on the landscape's clock, which is rebased every hour to
        // keep float precision.
        float Clock();

        Mat4 ViewProjection() const;
        Ray RayAt(double x, double y) const;
        // Where a point in the world appears in the window.
        WindowPoint ScreenPoint(Vec3 world) const;

        void Render(int width, int height);
        // Saves the next frame as a PNG (development).
        void Capture(const std::string& path);

    private:
        static gboolean OnTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data);
        static gboolean OnTickWait(gpointer data);
        static gboolean OnAmbient(gpointer data);

        AppContext& m_app;
        guint m_tick{};
        gint64 m_lastFrameTime{};
        // Waiting out the display's ticks between frames, when it is faster
        // than the cap on moving frames.
        guint m_tickWait{};
        bool m_fasterThanCap{};
        guint m_ambientTimer{};
        unsigned m_ambientInterval{};
        gint64 m_clockStart{};
        std::string m_capturePath;
    };
}
