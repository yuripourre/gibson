#pragma once

// When to start Gibson again after it exits: the GNOME extension's schedule
// (extension/extension.js), kept by gibson-supervisor on Windows.

namespace Gibson
{
    class RestartBackoff
    {
    public:
        static constexpr int MinDelay = 1;
        static constexpr int MaxDelay = 30;
        // A run this long was healthy: the next exit starts over at MinDelay.
        static constexpr double HealthyRunSeconds = 60;
        // Past this the cover stops hiding the wallpaper: Gibson is crash-looping.
        static constexpr int CoverMaxDelay = 4;

        // Gibson exited after running `ranSeconds`; returns the seconds to wait.
        int OnExit(double ranSeconds);
        // Whether the cover still hides the wallpaper while waiting.
        bool CoverAllowed() const { return m_next <= CoverMaxDelay; }
        // Asked to restart (a new build): no waiting and a fresh schedule.
        void Reset() { m_next = MinDelay; }

    private:
        int m_next{MinDelay};
    };
}
