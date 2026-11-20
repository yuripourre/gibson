#include "WebPart.h"

#include "Station.h"

namespace Gibson
{
    namespace
    {
        // The front right corner of the pad, past the ports: the tanks and the ports
        // stand behind it, so it is seen from the front.
        constexpr float PortX = 4.1f;
        constexpr float PortZ = 1.75f;

        // A USB-A socket standing on the pad, opening toward the camera: a solid steel
        // housing with a real hole in its front, a cavity with a dark back and lining, and
        // the blue tongue standing in it on the back wall, its contacts raised on it.
        // Plug a phone's browser in, as it were.
        constexpr float Width = 1.5f;
        constexpr float Depth = 0.5f;
        // The housing above and below the opening, and beside it.
        constexpr float Cap = 0.09f;
        constexpr float Side = 0.16f;
        // The opening.
        constexpr float OpeningHeight = 0.5f;
        // How deep the back wall is, so the cavity is Depth - BackWall deep.
        constexpr float BackWall = 0.1f;
        constexpr float Lining = 0.02f;
        constexpr float TongueWidth = 0.92f;
        constexpr float TongueHeight = 0.1f;
        constexpr float TongueLength = 0.3f;
        constexpr float TongueGlow = 0.7f;
        constexpr float ContactWidth = 0.1f;
        constexpr float ContactHeight = 0.018f;
        constexpr float ContactLength = 0.09f;
        constexpr float ContactStep = 0.21f;
        constexpr float ContactSetBack = 0.03f;
        constexpr float ContactGlow = 0.6f;
        constexpr float PickMargin = 0.05f;
    }

    void WebPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (!m_on)
        {
            return;
        }
        const Signals& signals = SignalsFor(context.dark);
        const Vec3 center = LocalStationCenter(context.district);
        const float x = center.x + PortX, z = center.z + PortZ;
        const float base = LocalScale().padHeight;
        // Brushed steel: light against the dark pad, mid grey against the light one.
        const Vec3 steel = context.dark ? Vec3{0.74f, 0.78f, 0.84f} : Vec3{0.42f, 0.46f, 0.53f};
        const Vec3 inside{0.03f, 0.04f, 0.06f};

        const float height = 2 * Cap + OpeningHeight;
        const float openingY = base + Cap + OpeningHeight / 2;
        const float openingWidth = Width - 2 * Side;
        const float cavityBack = z - Depth / 2 + BackWall;
        const float cavityDepth = Depth - BackWall;
        const float cavityZ = cavityBack + cavityDepth / 2;

        // The housing: floor and roof of the hole, its two sides, and its back.
        out.blocks.push_back(Block(x, base + Cap / 2, z, Width, Cap, Depth, steel));
        out.blocks.push_back(Block(x, base + height - Cap / 2, z, Width, Cap, Depth, steel));
        out.blocks.push_back(Block(x - Width / 2 + Side / 2, openingY, z, Side, OpeningHeight, Depth, steel));
        out.blocks.push_back(Block(x + Width / 2 - Side / 2, openingY, z, Side, OpeningHeight, Depth, steel));
        out.blocks.push_back(Block(x, openingY, z - Depth / 2 + BackWall / 2, openingWidth, OpeningHeight, BackWall, inside));
        // The lining of the cavity, dark, so the hole reads as a hole.
        out.blocks.push_back(Block(x, base + Cap + Lining / 2, cavityZ, openingWidth, Lining, cavityDepth, inside));
        out.blocks.push_back(Block(x, base + Cap + OpeningHeight - Lining / 2, cavityZ, openingWidth, Lining, cavityDepth, inside));
        out.blocks.push_back(Block(x - openingWidth / 2 + Lining / 2, openingY, cavityZ, Lining, OpeningHeight - 2 * Lining, cavityDepth, inside));
        out.blocks.push_back(Block(x + openingWidth / 2 - Lining / 2, openingY, cavityZ, Lining, OpeningHeight - 2 * Lining, cavityDepth, inside));

        // The tongue, lit blue like a USB 3 port, reaching from the back wall, with its contacts.
        const float tongueZ = cavityBack + TongueLength / 2;
        out.blocks.push_back(Lit(Block(x, openingY, tongueZ, TongueWidth, TongueHeight, TongueLength, signals.down), TongueGlow));
        const float contactZ = cavityBack + TongueLength - ContactSetBack - ContactLength / 2;
        for (int i = 0; i < 4; ++i)
        {
            const float contactX = x + (static_cast<float>(i) - 1.5f) * ContactStep;
            out.blocks.push_back(Lit(Block(contactX, openingY + TongueHeight / 2 + ContactHeight / 2, contactZ, ContactWidth, ContactHeight, ContactLength,
                                         signals.warn * 3.0f),
                ContactGlow));
        }

        out.boxes.push_back({{x - Width / 2 - PickMargin, base, z - Depth / 2 - PickMargin},
            {x + Width / 2 + PickMargin, base + height, z + Depth / 2 + PickMargin},
            {"Terminals in the browser", m_detail, {x, base + height, z}, 0, WebBeaconUri}});
    }
}
