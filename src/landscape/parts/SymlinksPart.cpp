#include "SymlinksPart.h"

#include "Theme.h"

namespace Gibson
{
    void SymlinksPart::Build(LandContext& context, LandGeometry& out) const
    {
        for (const LinkMark& link : m_links)
        {
            out.flows.push_back(Flow(link.x0, link.z0, link.x1, link.z1, 0.06f, FlowKind::Dashes, 0, 0, MarkerColor(context.dark), 0.7f));
        }
    }
}
