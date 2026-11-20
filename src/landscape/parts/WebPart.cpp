#include "WebPart.h"

#include "Station.h"

namespace Gibson
{
    namespace
    {
        // The front strip of the pad, right of the CPU's label: the tanks and the
        // ports stand behind it, so it is seen from the front.
        constexpr float BeaconX = 2.5f;
        constexpr float BeaconZ = 1.8f;
        constexpr float BaseWidth = 0.8f;
        constexpr float BaseHeight = 0.08f;
        constexpr float BaseDepth = 0.4f;
        constexpr float BarWidth = 0.16f;
        constexpr float BarStep = 0.24f;
        constexpr float BarHeights[3] = {0.25f, 0.45f, 0.65f};
        constexpr float BarGlow = 0.8f;
        constexpr float PickMargin = 0.1f;
    }

    void WebPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (!m_on)
        {
            return;
        }
        const Signals& signals = SignalsFor(context.dark);
        const Vec3 center = LocalStationCenter(context.district);
        const float x = center.x + BeaconX, z = center.z + BeaconZ;
        const float floor = LocalScale().padHeight;

        out.blocks.push_back(Block(x, floor + BaseHeight / 2, z, BaseWidth, BaseHeight, BaseDepth, signals.stone));
        float top = floor + BaseHeight;
        for (int i = 0; i < 3; ++i)
        {
            const float height = BarHeights[i];
            out.blocks.push_back(Lit(Block(x + (static_cast<float>(i) - 1) * BarStep, floor + BaseHeight + height / 2, z, BarWidth, height, BarWidth,
                                         signals.trace),
                BarGlow));
            top = std::max(top, floor + BaseHeight + height);
        }
        out.boxes.push_back({{x - BaseWidth / 2 - PickMargin, floor, z - BaseDepth / 2 - PickMargin},
            {x + BaseWidth / 2 + PickMargin, top, z + BaseDepth / 2 + PickMargin},
            {"Terminals in the browser", m_detail, {x, top, z}, 0, WebBeaconUri}});
    }
}
