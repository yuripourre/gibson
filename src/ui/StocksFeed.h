#pragma once

#include "Stocks.h"

#include <memory>

namespace Gibson
{
    class AppContext;

    // Fetches S&P 500 and MSFT while it is on, and shows them as mountains.
    // Off, it draws nothing and does not ask for quotes.
    class StocksFeed
    {
    public:
        explicit StocksFeed(AppContext& app);
        ~StocksFeed();
        StocksFeed(const StocksFeed&) = delete;
        StocksFeed& operator=(const StocksFeed&) = delete;

        void SetOn(bool on);
        // Remembers the range or the pace, and fetches again when the mountains are on.
        void SetSpan(StockSpan span);
        void SetPace(StockPace pace);
        // Fetches now, without waiting out the pace.
        void Refresh();
        // The main loop hands over a fetch. Empty is ignored.
        void Show(StockCharts charts);

    private:
        struct Impl;
        void Wake(bool clear);
        std::unique_ptr<Impl> m_impl;
    };
}
