#pragma once

#include "LandPart.h"
#include "Stocks.h"

#include <memory>

namespace Gibson
{
    struct ModelMesh;

    // How big a range is: the span its candles take, and the run down at each end.
    inline constexpr float StockRangeSpan = 22.0f;
    inline constexpr float StockRangeEndRun = 3.0f;
    inline constexpr float StockRangeWidth = StockRangeSpan + 2 * StockRangeEndRun;
    inline constexpr float StockRangeDepth = 16.0f;
    // The lowest price in view still stands as a hill; the highest is this tall.
    inline constexpr float StockPeakMin = 1.8f;
    inline constexpr float StockPeakMax = 7.5f;

    // Where the two ranges stand: centered on the district, just past the
    // river's far bank, clear of the other computers. This is the middle of
    // their crest line, on the floor.
    Vec3 StockRangeCenter(const District& district);

    // How tall the crest stands over a price, `low` and `high` being the
    // lowest and highest closes in the series.
    float StockPeakHeight(double price, double low, double high);

    // Two mountain ranges, S&P 500 and MSFT, drawn as a grid like the floor's
    // lines. The crest is the price line itself: each candle's close is a point
    // on it, so every peak is a real quote, and the highs stand tallest. With
    // no bars it draws nothing, which is how the ranges stay off.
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
        // Built when first drawn, per theme (light, dark) and range (index, MSFT);
        // new bars throw them away.
        mutable std::shared_ptr<const ModelMesh> m_meshes[2][2];
    };
}
