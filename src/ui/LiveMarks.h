#pragma once

#include "AppContext.h"

#include <gtk/gtk.h>

#include <string>

namespace Gibson
{
    // Keeps the landscape in step with the world: where command objects and
    // symlinks stand, the label atlas, and sampling running commands.
    class LiveMarks
    {
    public:
        explicit LiveMarks(AppContext& app);
        ~LiveMarks();

        void UpdateMarks();
        // Rasterizes the landscape's labels when they changed.
        void SyncLandLabels();
        // Loads the pictures of the apps the landscape shows when those changed.
        void SyncLandIcons();
        // A new GL context needs the labels and icons again.
        void ForgetLabels()
        {
            m_landKeyRequested.clear();
            m_iconsKeyRequested.clear();
            m_labelsAllowedAt = 0;
        }
        // Samples commands once a second, only while one is active.
        void CommandTimer();
        void StopCommandTimer();
        // The system monitor runs unless paused (and telemetry is on).
        void ApplyRunning();

    private:
        AppContext& m_app;
        std::string m_landKeyRequested;
        std::string m_iconsKeyRequested;
        guint m_commandTimer{};
        // Every label is laid out and rasterized again for any change, so a
        // title or status that keeps changing is followed only at this pace.
        gint64 m_labelsAllowedAt{};
        guint m_labelsTimer{};
    };
}
