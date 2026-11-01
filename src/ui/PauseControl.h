#pragma once

#include "AppContext.h"

#include <functional>

namespace Gibson
{
    // Pausing: covered by a maximized window or the lock screen, nothing runs.
    // Stops what runs on a timer, tells sharing the window is not watching,
    // and starts it all again on resume.
    class PauseControl
    {
    public:
        // `releaseKeys` lets go of held movement keys when pausing; `resumed`
        // catches up on what is not followed while paused.
        PauseControl(AppContext& app, std::function<void()> releaseKeys, std::function<void()> resumed)
            : m_app{app}
            , m_releaseKeys{std::move(releaseKeys)}
            , m_resumed{std::move(resumed)}
        {
        }

        void SetPaused(bool paused);

    private:
        AppContext& m_app;
        std::function<void()> m_releaseKeys;
        std::function<void()> m_resumed;
    };
}
