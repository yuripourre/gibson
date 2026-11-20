#pragma once

#include "LandPart.h"

#include <string>

namespace Gibson
{
    // What a double click on the beacon goes to: the QR code of the page.
    inline constexpr const char* WebBeaconUri = "gibson-web://self";

    // A tech well on this computer's pad while browser terminals are
    // on: a tube of stone around a glowing shaft. Hovering says where the page is; a click shows its QR code.
    class WebPart : public LandPart
    {
    public:
        // `detail` is the hover text (the address); off draws nothing.
        void Set(bool on, std::string detail)
        {
            m_on = on;
            m_detail = std::move(detail);
        }
        bool On() const { return m_on; }

        void Update(const SystemSnapshot&, LandContext&) override {}
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }

    private:
        bool m_on{};
        std::string m_detail;
    };
}
