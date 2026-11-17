#include "PauseControl.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "LiveMarks.h"
#include "Sharing.h"
#include "WindowPreviews.h"

#include <iostream>

#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace Gibson
{
    void PauseControl::SetPaused(bool paused)
    {
        if (paused == m_app.paused)
        {
            return;
        }
        m_app.paused = paused;
        std::cout << (paused ? "paused" : "resumed") << std::endl;
        if (paused)
        {
            m_app.highlights->CancelCard();
            m_releaseKeys();
            m_app.frames->Stop();
            m_app.marks->StopCommandTimer();
            // Nobody can see them, and capture is not free.
            m_app.previews->Sync();
        }
        m_app.sharing->SetWatching(!paused);
        m_app.marks->ApplyRunning();
#ifdef __GLIBC__
        if (paused)
        {
            // Hand back the pages what just stopped has freed: glibc keeps
            // them in its arenas otherwise, for as long as Gibson stays covered.
            malloc_trim(0);
        }
#endif
        if (!paused)
        {
            m_resumed();
            m_app.marks->CommandTimer();
            m_app.frames->Animate();
            m_app.frames->Ambient();
            m_app.frames->Invalidate();
        }
    }
}
