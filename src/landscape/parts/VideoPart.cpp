#include "VideoPart.h"

namespace Gibson
{
    void VideoPart::Update(const SystemSnapshot& s, LandContext& context)
    {
        (void)context;
        if (s.vramTotal <= 0)
        {
            m_state.used = 0;
            return;
        }
        Snap(m_state.used, static_cast<float>(s.vramUsed / s.vramTotal), 0.01f);
    }

    void VideoPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (context.snapshot == nullptr || context.snapshot->vramTotal <= 0)
        {
            return;
        }
        BuildVideo(context.district, m_state, *context.snapshot, context.dark, out);
    }
}
