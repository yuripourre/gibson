#include "VideoPart.h"

namespace Gibson
{
    void VideoPart::Update(const SystemSnapshot& s, LandContext& context)
    {
        (void)context;
        m_state.used.resize(s.gpus.size(), 0.0f);
        for (size_t i = 0; i < s.gpus.size(); ++i)
        {
            const VideoMemory& gpu = s.gpus[i];
            Snap(m_state.used[i], gpu.total > 0 ? static_cast<float>(gpu.used / gpu.total) : 0.0f, 0.01f);
        }
    }

    void VideoPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (context.snapshot == nullptr || context.snapshot->gpus.empty())
        {
            return;
        }
        BuildVideo(context.district, m_state, *context.snapshot, context.dark, out);
    }
}
