#pragma once

#include "LandPart.h"
#include "Stocks.h"

namespace Gibson
{
    // Where the stock island stands: centered on the district, just past the
    // river's far bank, clear of the other computers.
    Vec3 StockIslandCenter(const District& district);

    // Two panels, S&P 500 and MSFT. With no bars it draws nothing, which is
    // how the island stays off.
    class StocksPart : public LandPart
    {
    public:
        // False when these are the bars it already shows.
        bool Set(StockCharts charts);

        void Update(const SystemSnapshot&, LandContext&) override {}
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }

    private:
        StockCharts m_charts;
    };
}
