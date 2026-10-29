#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace Gibson
{
    // Where a disk is heading: one reading kept every 5 minutes for the
    // last hour, enough to tell a filling disk from a jittering one.
    class FillTrend
    {
    public:
        // `time` in microseconds on a monotonic clock.
        void Add(int64_t time, double used);
        // Seconds until `total` at the pace since the oldest kept reading,
        // given the reading `used` at `time`; 0 when not filling, when
        // there is under 15 minutes of history, or when it is over 30 days away.
        double FullIn(int64_t time, double used, double total) const;

    private:
        std::vector<std::pair<int64_t, double>> m_points;
    };
}
