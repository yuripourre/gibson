#include "FillTrend.h"

namespace Gibson
{
    void FillTrend::Add(int64_t time, double used)
    {
        constexpr int64_t Every = 5 * 60 * 1'000'000LL;
        constexpr size_t Kept = 13;
        if (!m_points.empty() && time - m_points.back().first < Every)
        {
            return;
        }
        m_points.emplace_back(time, used);
        if (m_points.size() > Kept)
        {
            m_points.erase(m_points.begin());
        }
    }

    double FillTrend::FullIn(int64_t time, double used, double total) const
    {
        constexpr double MinSpan = 15 * 60;
        constexpr double MaxAhead = 30 * 24 * 3600;
        if (m_points.empty())
        {
            return 0;
        }
        const auto& [since, before] = m_points.front();
        const double span = static_cast<double>(time - since) / 1e6;
        if (span < MinSpan || used <= before)
        {
            return 0;
        }
        const double ahead = (total - used) / ((used - before) / span);
        return ahead > 0 && ahead <= MaxAhead ? ahead : 0;
    }
}
