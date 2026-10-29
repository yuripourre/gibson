#pragma once

#include <epoxy/gl.h>
#include <glib.h>

#include <cstdint>

namespace Gibson
{
    // Development profiling: GPU time per frame (averaged over 30 frames) and
    // how many frames are drawn at all (idle should mean none), printed to
    // stdout. Inert unless started.
    class GpuTimer
    {
    public:
        // GPU timing needs ARB_timer_query (core in GL 3.3) or, on GLES,
        // EXT_disjoint_timer_query.
        void Realize(bool useEs, bool enabled);
        void Unrealize();

        void BeginFrame();
        void EndFrame();
        // Blocks drawn of those there are, this frame (logged with the timing).
        void NoteBlocks(uint32_t drawn, uint32_t total)
        {
            m_blocksDrawn = drawn;
            m_blocksTotal = total;
        }

    private:
        void Read();

        bool m_enabled{};
        bool m_useEs{};
        GLuint m_query{};
        bool m_pending{};
        double m_msTotal{};
        int m_samples{};
        uint32_t m_blocksDrawn{}, m_blocksTotal{};
        int m_frames{};
        gint64 m_framesSince{};
    };
}
