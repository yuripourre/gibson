#include "StocksPart.h"

#include "River.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Two panels side by side, with a gap between them and a margin at the edges.
        constexpr float PanelWidth = 9.2f;
        constexpr float PanelGap = 0.9f;
        constexpr float PadSideMargin = 0.45f;
        constexpr float StockPadWidth = PanelWidth * 2 + PanelGap + PadSideMargin * 2;
        constexpr float StockPadDepth = 4.4f;
        // Clear of the far bank, so the pad does not sit in the water.
        constexpr float StockFarGap = 1.2f;
        constexpr float StockChartInset = 0.35f;
        constexpr float StockChartHeight = 1.6f;
        constexpr float BodyToPitch = 0.62f;
        constexpr float WickToBody = 0.28f;
        constexpr float MaxBodyWidth = 0.22f;
        constexpr float MinWickWidth = 0.02f;
        constexpr float StockBodyDepth = 0.16f;
        constexpr float StockWickDepth = 0.05f;
        // A candle that opened where it closed still has a body.
        constexpr float StockDojiHeight = 0.02f;
        constexpr float StockCandleGlow = 0.2f;
        constexpr float StockPickLift = 0.05f;
        // Past the front lip, toward the camera, clear of the candles and the river.
        constexpr float StockLabelForward = 0.55f;

        StationScale StockScale()
        {
            StationScale scale = IslandScale();
            scale.padWidth = StockPadWidth;
            scale.padDepth = StockPadDepth;
            return scale;
        }

        void BuildPanel(const std::vector<StockBar>& bars, const char* name, float panelX, float centerZ, float base, const Signals& signals,
            const TextColors& text, LandGeometry& out)
        {
            if (bars.empty())
            {
                return;
            }
            double low = bars.front().low;
            double high = bars.front().high;
            for (const StockBar& bar : bars)
            {
                low = std::min({low, bar.open, bar.high, bar.low, bar.close});
                high = std::max({high, bar.open, bar.high, bar.low, bar.close});
            }
            const double range = high - low;
            const auto priceY = [&](double price) {
                if (!(range > 0))
                {
                    return base + StockChartHeight / 2;
                }
                return base + static_cast<float>((price - low) / range) * StockChartHeight;
            };

            const float pitch = (PanelWidth - 2 * StockChartInset) / static_cast<float>(bars.size());
            const float bodyWidth = std::min(MaxBodyWidth, pitch * BodyToPitch);
            const float wickWidth = std::max(MinWickWidth, bodyWidth * WickToBody);
            const float origin = panelX - pitch * static_cast<float>(bars.size()) / 2 + pitch / 2;
            for (size_t i = 0; i < bars.size(); ++i)
            {
                const StockBar& bar = bars[i];
                const float x = origin + pitch * static_cast<float>(i);
                const Vec3 color = bar.close >= bar.open ? signals.ok : signals.hot;
                const float wickBottom = priceY(std::min(bar.low, bar.high));
                const float wickTop = priceY(std::max(bar.low, bar.high));
                const float wickHeight = std::max(StockDojiHeight, wickTop - wickBottom);
                out.blocks.push_back(Lit(Block(x, wickBottom, centerZ, wickWidth, wickHeight, StockWickDepth, color), StockCandleGlow));

                const float bodyBottom = priceY(std::min(bar.open, bar.close));
                const float bodyTop = priceY(std::max(bar.open, bar.close));
                const float bodyHeight = std::max(StockDojiHeight, bodyTop - bodyBottom);
                out.blocks.push_back(Lit(Block(x, bodyBottom, centerZ, bodyWidth, bodyHeight, StockBodyDepth, color), StockCandleGlow));

                const float top = std::max(wickBottom + wickHeight, bodyBottom + bodyHeight);
                out.boxes.push_back({{x - pitch / 2, base, centerZ - StockBodyDepth}, {x + pitch / 2, top + StockPickLift, centerZ + StockBodyDepth},
                    {bar.date, StockHoverDetail(bar), {x, top, centerZ}, 0, StockIslandUri}});
            }
            const double start = bars.front().open;
            const double now = bars.back().close;
            const std::string change = FormatRangeChange(start, now);
            const std::string caption = std::string(name) + " · " + FormatQuote(now) + (change.empty() ? "" : " · " + change);
            out.labels.push_back(PadLabel(caption, panelX, centerZ + StockPadDepth / 2 + TankLabelGap + StockLabelForward, TankLabelHeight,
                now >= start ? text.ok : text.alert));
        }
    }

    Vec3 StockIslandCenter(const District& district)
    {
        return {district.ox, 0, RiverFarEdge(district) - StockFarGap - StockPadDepth / 2};
    }

    bool StocksPart::Set(StockCharts charts)
    {
        if (charts == m_charts)
        {
            return false;
        }
        m_charts = std::move(charts);
        return true;
    }

    void StocksPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (m_charts.empty())
        {
            return;
        }
        const Signals& signals = SignalsFor(context.dark);
        const TextColors& text = TextColorsFor(context.dark);
        const StationScale scale = StockScale();
        const Vec3 center = StockIslandCenter(context.district);
        BuildStationPad(center.x, center.z, scale, PadRimFor(signals, true), out);
        BuildPadDeck(center.x, center.z, StockPadWidth, StockPadDepth, scale, signals, out);
        // The deck itself, under the candles, so a click on the empty pad still opens the menu.
        out.boxes.push_back({{center.x - StockPadWidth / 2, 0, center.z - StockPadDepth / 2},
            {center.x + StockPadWidth / 2, scale.padHeight, center.z + StockPadDepth / 2},
            {"Stocks", std::string(StockIndexName) + " and " + StockMsftName, {center.x, scale.padHeight, center.z}, 0, StockIslandUri}});

        const float left = center.x - (PanelGap / 2 + PanelWidth / 2);
        const float right = center.x + (PanelGap / 2 + PanelWidth / 2);
        BuildPanel(m_charts.index, StockIndexName, left, center.z, scale.padHeight, signals, text, out);
        BuildPanel(m_charts.msft, StockMsftName, right, center.z, scale.padHeight, signals, text, out);
    }
}
