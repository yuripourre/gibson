#include "StocksPart.h"

#include "ModelMesh.h"
#include "River.h"
#include "Station.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // The two ranges side by side, with a valley of floor between them.
        constexpr float RangeGap = 2.0f;
        // Clear of the far bank, with room for the names in front of the foot.
        constexpr float StockFarGap = 2.6f;
        constexpr float HalfDepth = StockRangeDepth / 2;
        // How far the slopes reach at the foot of the lowest ground, and at the
        // tallest peak, as a share of the half depth.
        constexpr float FootReachMin = 0.35f;
        // How sharply the slopes fall from the crest: above 1 they are concave,
        // steep at the top and gentle toward the foot, as worn mountains are.
        constexpr float SlopeCurve = 1.35f;
        constexpr float EndCurve = 1.4f;
        // Spurs and gullies down the flanks; none on the crest, none at the foot.
        constexpr float Roughness = 0.16f;
        // How wide the massif under the crest is smoothed, and how far down
        // the slopes (a share of their reach) it takes over from the crest.
        constexpr float MassifSpread = 1.8f;
        constexpr float MassifFrom = 0.45f;
        // The mesh is cut this fine; candle points are always on a column.
        constexpr float Cell = 0.3f;
        // A grid line about this often, either way.
        constexpr float LineSpacing = 0.6f;
        constexpr float LineHalfWidth = 0.022f;
        constexpr float CrestHalfWidth = 0.06f;
        // Off the surface along its normal, so the lines do not fight the fill.
        constexpr float LineLift = 0.03f;
        constexpr float CrestLift = 0.05f;
        // Flat floor (ends of the footprint) is not drawn: the floor is there.
        constexpr float Ground = 0.01f;
        // Lit markers on the peaks, and a larger one on the latest quote.
        constexpr float PeakMarker = 0.16f;
        constexpr float NowMarker = 0.28f;
        constexpr float MarkerGlow = 0.55f;
        // How many candles each way a peak stands above.
        constexpr size_t PeakWindowDivisor = 16;
        constexpr float StockPickLift = 0.1f;
        constexpr float DeckPickHeight = 0.3f;
        constexpr float StockLabelHeight = 0.9f;
        constexpr float StockLabelForward = 1.0f;
        // Lines a little past their color: the sun and the shade take some of it.
        constexpr float LineBoost = 1.2f;
        constexpr float RangeShadowOpacity = 0.4f;
        constexpr float RangeShadowBlur = 2.5f;

        struct RangeColors
        {
            Vec3 fillLow, fillHigh, line, up, down;
        };

        RangeColors ColorsFor(bool dark)
        {
            const Palette& palette = PaletteFor(dark);
            const Signals& signals = SignalsFor(dark);
            if (dark)
            {
                // The floor's navy, deepening into the slopes, and its lines lit cyan.
                return {Hex(0x0a1f58), Hex(0x14317c), palette.rimLight * LineBoost, signals.ok * LineBoost, signals.hot * LineBoost};
            }
            return {Hex(0xdce8f8), Hex(0xeef4fc), palette.floorLine, signals.ok, signals.hot};
        }

        // The crest and its slopes for one series, in the range's own frame:
        // x across, the crest along z = 0, standing on y = 0.
        struct Terrain
        {
            std::vector<float> xs, zs;
            // One column per candle, on its point of the crest.
            std::vector<size_t> barColumns;
            std::vector<float> peaks;
            size_t crestRow{};
            std::vector<float> heights;

            float At(size_t column, size_t row) const { return heights[column * zs.size() + row]; }
            Vec3 Point(size_t column, size_t row) const { return {xs[column], At(column, row), zs[row]}; }
            Vec3 Normal(size_t column, size_t row) const
            {
                const size_t c0 = column > 0 ? column - 1 : column, c1 = std::min(column + 1, xs.size() - 1);
                const size_t r0 = row > 0 ? row - 1 : row, r1 = std::min(row + 1, zs.size() - 1);
                const float dx = (At(c1, row) - At(c0, row)) / (xs[c1] - xs[c0]);
                const float dz = (At(column, r1) - At(column, r0)) / (zs[r1] - zs[r0]);
                return Normalize({-dx, 1, -dz});
            }
        };

        float Reach(float crest)
        {
            return HalfDepth * (FootReachMin + (1 - FootReachMin) * std::clamp(crest / StockPeakMax, 0.0f, 1.0f));
        }

        // Steady folds, the same for the same place: no dice, so a redraw keeps its mountains.
        float Folds(float x, float z)
        {
            return 0.6f * std::sin(x * 1.7f + std::sin(z * 0.9f) * 1.3f) + 0.4f * std::sin(x * 0.63f - z * 1.1f);
        }

        void AddSteps(std::vector<float>& xs, float from, float to)
        {
            const int steps = std::max(1, static_cast<int>(std::ceil((to - from) / Cell - 1e-4f)));
            for (int i = 1; i <= steps; ++i)
            {
                xs.push_back(from + (to - from) * static_cast<float>(i) / static_cast<float>(steps));
            }
        }

        Terrain MakeTerrain(const std::vector<float>& peaks)
        {
            Terrain t;
            t.peaks = peaks;
            const size_t n = peaks.size();
            const float pitch = StockRangeSpan / static_cast<float>(n);
            const auto barX = [&](size_t i) { return -StockRangeSpan / 2 + pitch * (static_cast<float>(i) + 0.5f); };

            t.xs.push_back(-StockRangeWidth / 2);
            AddSteps(t.xs, -StockRangeWidth / 2, barX(0));
            t.barColumns.push_back(t.xs.size() - 1);
            for (size_t i = 1; i < n; ++i)
            {
                AddSteps(t.xs, barX(i - 1), barX(i));
                t.barColumns.push_back(t.xs.size() - 1);
            }
            AddSteps(t.xs, barX(n - 1), StockRangeWidth / 2);

            const int half = static_cast<int>(std::ceil(HalfDepth / Cell));
            for (int r = -half; r <= half; ++r)
            {
                t.zs.push_back(HalfDepth * static_cast<float>(r) / static_cast<float>(half));
            }
            t.crestRow = static_cast<size_t>(half);

            // The crest: the price line between the candles, running down to the
            // floor past the first and the last.
            const float firstX = barX(0), lastX = barX(n - 1);
            const auto crest = [&](float x) {
                if (x <= firstX)
                {
                    const float u = (firstX - x) / (firstX + StockRangeWidth / 2);
                    return peaks.front() * std::pow(std::max(0.0f, 1 - u), EndCurve);
                }
                if (x >= lastX)
                {
                    const float u = (x - lastX) / (StockRangeWidth / 2 - lastX);
                    return peaks.back() * std::pow(std::max(0.0f, 1 - u), EndCurve);
                }
                const float f = (x - firstX) / pitch;
                const size_t i = std::min(static_cast<size_t>(f), n - 2);
                const float s = f - static_cast<float>(i);
                return peaks[i] + (peaks[i + 1] - peaks[i]) * s;
            };

            // Under the crest, a massif: the crest smoothed wide, so the slopes
            // fall in broad shoulders and only the peaks above them are jagged.
            std::vector<float> ridge, massif;
            for (float x : t.xs)
            {
                ridge.push_back(crest(x));
            }
            for (float x : t.xs)
            {
                float sum = 0, weight = 0;
                for (size_t c = 0; c < t.xs.size(); ++c)
                {
                    const float d = (t.xs[c] - x) / MassifSpread;
                    const float w = std::exp(-0.5f * d * d) * (c > 0 && c + 1 < t.xs.size() ? (t.xs[c + 1] - t.xs[c - 1]) / 2 : Cell / 2);
                    sum += ridge[c] * w;
                    weight += w;
                }
                massif.push_back(weight > 0 ? sum / weight : 0);
            }

            t.heights.reserve(t.xs.size() * t.zs.size());
            for (size_t c = 0; c < t.xs.size(); ++c)
            {
                const float x = t.xs[c];
                // The footprint follows the massif, so its outline is smooth too.
                const float reach = Reach(std::max(ridge[c], massif[c]));
                for (float z : t.zs)
                {
                    const float u = std::abs(z) / reach;
                    if (u >= 1)
                    {
                        t.heights.push_back(0);
                        continue;
                    }
                    const float shoulder = std::min(1.0f, u / MassifFrom);
                    const float top = ridge[c] + (massif[c] - ridge[c]) * shoulder * shoulder * (3 - 2 * shoulder);
                    const float h = top * std::pow(1 - u, SlopeCurve) * (1 + Roughness * 4 * u * (1 - u) * Folds(x, z));
                    t.heights.push_back(std::max(0.0f, h));
                }
            }
            return t;
        }

        void AddVertex(ModelMesh& mesh, Vec3 p, Vec3 n, Vec3 color)
        {
            mesh.vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {color.x, color.y, color.z}});
        }

        // a, b, c counterclockwise seen from `up`'s side.
        void AddTriangle(ModelMesh& mesh, uint32_t a, uint32_t b, uint32_t c, Vec3 up)
        {
            const auto at = [&](uint32_t i) { return Vec3{mesh.vertices[i].position[0], mesh.vertices[i].position[1], mesh.vertices[i].position[2]}; };
            if (Dot(Cross(at(b) - at(a), at(c) - at(a)), up) >= 0)
            {
                mesh.indices.insert(mesh.indices.end(), {a, b, c});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {a, c, b});
            }
        }

        // A strip lying on the surface through grid points `path`, `halfWidth`
        // either side, colored per leg by `legColor`.
        template <typename LegColor>
        void AddRibbon(ModelMesh& mesh, const Terrain& t, const std::vector<std::pair<size_t, size_t>>& path, float halfWidth, float lift, LegColor legColor)
        {
            const size_t count = path.size();
            std::vector<Vec3> left(count), right(count), normals(count);
            for (size_t i = 0; i < count; ++i)
            {
                const auto [c, r] = path[i];
                const Vec3 before = t.Point(path[i > 0 ? i - 1 : i].first, path[i > 0 ? i - 1 : i].second);
                const Vec3 after = t.Point(path[std::min(i + 1, count - 1)].first, path[std::min(i + 1, count - 1)].second);
                const Vec3 n = t.Normal(c, r);
                Vec3 side = Cross(n, after - before);
                const float length = Length(side);
                side = length > 1e-6f ? side * (halfWidth / length) : Vec3{0, 0, 0};
                const Vec3 p = t.Point(c, r) + n * lift;
                left[i] = p + side;
                right[i] = p - side;
                normals[i] = n;
            }
            for (size_t i = 0; i + 1 < count; ++i)
            {
                if (t.At(path[i].first, path[i].second) < Ground && t.At(path[i + 1].first, path[i + 1].second) < Ground)
                {
                    continue;
                }
                const Vec3 color = legColor(i);
                const auto first = static_cast<uint32_t>(mesh.vertices.size());
                AddVertex(mesh, left[i], normals[i], color);
                AddVertex(mesh, right[i], normals[i], color);
                AddVertex(mesh, right[i + 1], normals[i + 1], color);
                AddVertex(mesh, left[i + 1], normals[i + 1], color);
                const Vec3 up = normals[i] + normals[i + 1];
                AddTriangle(mesh, first, first + 1, first + 2, up);
                AddTriangle(mesh, first, first + 2, first + 3, up);
            }
        }

        std::shared_ptr<const ModelMesh> MakeRangeMesh(const Terrain& t, const std::vector<bool>& rising, bool dark)
        {
            const RangeColors colors = ColorsFor(dark);
            auto mesh = std::make_shared<ModelMesh>();
            const size_t columns = t.xs.size(), rows = t.zs.size();

            // The fill, smooth shaded, lighter as it climbs.
            for (size_t c = 0; c < columns; ++c)
            {
                for (size_t r = 0; r < rows; ++r)
                {
                    const float h = t.At(c, r);
                    AddVertex(*mesh, t.Point(c, r), t.Normal(c, r), Lerp(colors.fillLow, colors.fillHigh, std::clamp(h / StockPeakMax, 0.0f, 1.0f)));
                }
            }
            const auto index = [&](size_t c, size_t r) { return static_cast<uint32_t>(c * rows + r); };
            for (size_t c = 0; c + 1 < columns; ++c)
            {
                for (size_t r = 0; r + 1 < rows; ++r)
                {
                    if (std::max({t.At(c, r), t.At(c + 1, r), t.At(c, r + 1), t.At(c + 1, r + 1)}) < Ground)
                    {
                        continue;
                    }
                    // Split toward the crest, so the cells on both slopes fold the same way.
                    const bool toward = (r < t.crestRow);
                    const Vec3 up{0, 1, 0};
                    if (toward)
                    {
                        AddTriangle(*mesh, index(c, r), index(c + 1, r), index(c + 1, r + 1), up);
                        AddTriangle(*mesh, index(c, r), index(c + 1, r + 1), index(c, r + 1), up);
                    }
                    else
                    {
                        AddTriangle(*mesh, index(c, r), index(c + 1, r), index(c, r + 1), up);
                        AddTriangle(*mesh, index(c + 1, r), index(c + 1, r + 1), index(c, r + 1), up);
                    }
                }
            }

            // The grid: lines along the range, and lines down the slopes.
            const size_t rowEvery = std::max<size_t>(1, static_cast<size_t>(std::lround(LineSpacing / (t.zs[1] - t.zs[0]))));
            const auto plain = [&](size_t) { return colors.line; };
            for (size_t r = t.crestRow % rowEvery; r < rows; r += rowEvery)
            {
                std::vector<std::pair<size_t, size_t>> path;
                for (size_t c = 0; c < columns; ++c)
                {
                    path.emplace_back(c, r);
                }
                AddRibbon(*mesh, t, path, LineHalfWidth, LineLift, plain);
            }
            float lastLine = -StockRangeWidth;
            for (size_t c = 0; c < columns; ++c)
            {
                if (t.xs[c] - lastLine < LineSpacing - 1e-3f && c + 1 != columns)
                {
                    continue;
                }
                lastLine = t.xs[c];
                std::vector<std::pair<size_t, size_t>> path;
                for (size_t r = 0; r < rows; ++r)
                {
                    path.emplace_back(c, r);
                }
                AddRibbon(*mesh, t, path, LineHalfWidth, LineLift, plain);
            }

            // The price line along the crest, each leg green where it rose and
            // orange where it fell.
            std::vector<std::pair<size_t, size_t>> crest;
            // The leg from each point of the crest belongs to the candle it climbs to.
            std::vector<size_t> legBar;
            size_t bar = 1;
            for (size_t c = t.barColumns.front(); c <= t.barColumns.back(); ++c)
            {
                crest.emplace_back(c, t.crestRow);
                while (bar + 1 < t.barColumns.size() && c >= t.barColumns[bar])
                {
                    ++bar;
                }
                legBar.push_back(std::min(bar, t.barColumns.size() - 1));
            }
            if (crest.size() > 1)
            {
                AddRibbon(*mesh, t, crest, CrestHalfWidth, CrestLift, [&](size_t leg) { return rising[legBar[leg]] ? colors.up : colors.down; });
            }

            mesh->size = {StockRangeWidth, StockPeakMax * (1 + Roughness), StockRangeDepth};
            mesh->colored = true;
            return mesh;
        }

        double Low(const std::vector<StockBar>& bars)
        {
            double low = bars.front().close;
            for (const StockBar& bar : bars)
            {
                low = std::min(low, bar.close);
            }
            return low;
        }

        double High(const std::vector<StockBar>& bars)
        {
            double high = bars.front().close;
            for (const StockBar& bar : bars)
            {
                high = std::max(high, bar.close);
            }
            return high;
        }

        std::vector<float> PeakHeights(const std::vector<StockBar>& bars)
        {
            const double low = Low(bars), high = High(bars);
            std::vector<float> peaks;
            for (const StockBar& bar : bars)
            {
                peaks.push_back(StockPeakHeight(bar.close, low, high));
            }
            return peaks;
        }

        // A candle's leg of the crest rises when it closed at or above the one before.
        std::vector<bool> Rising(const std::vector<StockBar>& bars)
        {
            std::vector<bool> rising;
            for (size_t i = 0; i < bars.size(); ++i)
            {
                rising.push_back(bars[i].close >= (i > 0 ? bars[i - 1].close : bars[i].open));
            }
            return rising;
        }

        // The candles that stand above their neighbors: the summits of the range.
        bool IsSummit(const std::vector<float>& peaks, size_t i)
        {
            const size_t window = std::max<size_t>(1, peaks.size() / PeakWindowDivisor);
            const size_t from = i > window ? i - window : 0;
            const size_t to = std::min(peaks.size() - 1, i + window);
            for (size_t j = from; j <= to; ++j)
            {
                // The first of equal heights is the summit.
                if (peaks[j] > peaks[i] || (j < i && peaks[j] == peaks[i]))
                {
                    return false;
                }
            }
            return true;
        }

        void BuildRange(const std::vector<StockBar>& bars, const char* name, std::shared_ptr<const ModelMesh>& mesh, float rangeX, float crestZ,
            bool dark, LandGeometry& out)
        {
            if (bars.empty())
            {
                return;
            }
            const Signals& signals = SignalsFor(dark);
            const TextColors& text = TextColorsFor(dark);
            const std::vector<float> peaks = PeakHeights(bars);
            if (!mesh)
            {
                mesh = MakeRangeMesh(MakeTerrain(peaks), Rising(bars), dark);
            }
            AddModelInstance(out, mesh, {{rangeX, 0, crestZ}, 1, {1, 1, 1}, 0});

            const Vec3 sun = SunDirection();
            const float reach = StockPeakMax * 0.3f;
            out.shadows.push_back({{rangeX - sun.x / sun.y * reach, crestZ - sun.z / sun.y * reach},
                {StockRangeWidth * 0.42f, HalfDepth * 0.75f}, HalfDepth * 0.6f, RangeShadowOpacity, RangeShadowBlur, 0});

            const float pitch = StockRangeSpan / static_cast<float>(bars.size());
            for (size_t i = 0; i < bars.size(); ++i)
            {
                const StockBar& bar = bars[i];
                const float x = rangeX - StockRangeSpan / 2 + pitch * (static_cast<float>(i) + 0.5f);
                const float top = peaks[i];
                const bool now = i + 1 == bars.size();
                if (now || IsSummit(peaks, i))
                {
                    const float size = now ? NowMarker : PeakMarker;
                    const Vec3 color = bar.close >= bar.open ? signals.ok : signals.hot;
                    out.blocks.push_back(Lit(Block(x, top + CrestLift - size * 0.3f, crestZ, size, size, size, color), MarkerGlow));
                }
                const float halfDepth = Reach(top) / 2;
                out.boxes.push_back({{x - pitch / 2, 0, crestZ - halfDepth}, {x + pitch / 2, top + StockPickLift, crestZ + halfDepth},
                    {bar.date, StockHoverDetail(bar), {x, top, crestZ}, 0, StockIslandUri}});
            }
            // The foot of the whole range, so a click low on the slopes still opens the menu.
            out.boxes.push_back({{rangeX - StockRangeWidth / 2, 0, crestZ - HalfDepth}, {rangeX + StockRangeWidth / 2, DeckPickHeight, crestZ + HalfDepth},
                {"Stocks", std::string(StockIndexName) + " and " + StockMsftName, {rangeX, DeckPickHeight, crestZ}, 0, StockIslandUri}});

            const double start = bars.front().open;
            const double latest = bars.back().close;
            const std::string change = FormatRangeChange(start, latest);
            const std::string caption = std::string(name) + " · " + FormatQuote(latest) + (change.empty() ? "" : " · " + change);
            out.labels.push_back(PadLabel(caption, rangeX, crestZ + HalfDepth + StockLabelForward, StockLabelHeight, latest >= start ? text.ok : text.alert));
        }
    }

    Vec3 StockRangeCenter(const District& district)
    {
        return {district.ox, 0, RiverFarEdge(district) - StockFarGap - HalfDepth};
    }

    float StockPeakHeight(double price, double low, double high)
    {
        const double range = high - low;
        if (!(range > 0))
        {
            return (StockPeakMin + StockPeakMax) / 2;
        }
        const double share = std::clamp((price - low) / range, 0.0, 1.0);
        return StockPeakMin + static_cast<float>(share) * (StockPeakMax - StockPeakMin);
    }

    bool StocksPart::Set(StockCharts charts)
    {
        if (charts == m_charts)
        {
            return false;
        }
        m_charts = std::move(charts);
        for (auto& theme : m_meshes)
        {
            for (auto& mesh : theme)
            {
                mesh.reset();
            }
        }
        return true;
    }

    void StocksPart::Build(LandContext& context, LandGeometry& out) const
    {
        if (m_charts.empty())
        {
            return;
        }
        const Vec3 center = StockRangeCenter(context.district);
        const float offset = RangeGap / 2 + StockRangeWidth / 2;
        auto& meshes = m_meshes[context.dark ? 1 : 0];
        BuildRange(m_charts.index, StockIndexName, meshes[0], center.x - offset, center.z, context.dark, out);
        BuildRange(m_charts.msft, StockMsftName, meshes[1], center.x + offset, center.z, context.dark, out);
    }
}
