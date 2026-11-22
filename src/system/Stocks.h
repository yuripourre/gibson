#pragma once

// S&P 500 and MSFT candles. The mountains are off until asked; nothing here runs
// on the one-second sampler.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // One candle, oldest first in a series. `date` is the local time, for the hover.
    struct StockBar
    {
        std::string date;
        int64_t time{};
        double open{};
        double high{};
        double low{};
        double close{};

        bool operator==(const StockBar&) const = default;
    };

    // The two mountain ranges past the river.
    struct StockCharts
    {
        std::vector<StockBar> index;
        std::vector<StockBar> msft;

        bool operator==(const StockCharts&) const = default;
        bool empty() const { return index.empty() && msft.empty(); }
    };

    enum class StockSpan
    {
        Day,
        ThreeDays,
        Week,
    };

    enum class StockPace
    {
        Hour,
        Minute,
        FiveSeconds,
    };

    // How many candles one panel will draw. A longer reply keeps the newest.
    inline constexpr size_t StockMaxBars = 120;
    // How long one quote fetch may take.
    inline constexpr int StockFetchTimeoutSeconds = 15;
    inline constexpr int StockPaceHourSeconds = 60 * 60;
    inline constexpr int StockPaceMinuteSeconds = 60;
    inline constexpr int StockPaceFiveSeconds = 5;
    // The chart reply is a few hundred kilobytes; stop past this.
    inline constexpr size_t StockMaxBytes = 2 * 1024 * 1024;
    inline constexpr int StockMaxRedirects = 2;
    inline constexpr int StockQuotePort = 443;
    // This host serves the chart to a browser. A bare client name is refused.
    inline constexpr const char* StockChartHost = "query1.finance.yahoo.com";
    inline constexpr const char* StockUserAgent = "Mozilla/5.0";
    inline constexpr const char* StockIndexSymbol = "%5EGSPC";
    inline constexpr const char* StockMsftSymbol = "MSFT";
    inline constexpr const char* StockIndexName = "S&P 500";
    inline constexpr const char* StockMsftName = "MSFT";
    // Right-clicking the mountains opens their menu.
    inline constexpr const char* StockIslandUri = "gibson-stocks://island";

    inline constexpr const char* StockSpanDayAction = "stocks-span-1d";
    inline constexpr const char* StockSpanThreeDaysAction = "stocks-span-3d";
    inline constexpr const char* StockSpanWeekAction = "stocks-span-7d";
    inline constexpr const char* StockPaceHourAction = "stocks-pace-1h";
    inline constexpr const char* StockPaceMinuteAction = "stocks-pace-1m";
    inline constexpr const char* StockPaceFiveSecondsAction = "stocks-pace-5s";
    inline constexpr const char* StockRefreshAction = "stocks-refresh";

    // "1d", "3d", "7d". Unknown text is one day.
    const char* StockSpanToken(StockSpan span);
    StockSpan StockSpanFromToken(std::string_view token);
    // "5m", "15m", "1h": the candle size for that range.
    const char* StockInterval(StockSpan span);
    // "1h", "1m", "5s". Unknown text is one hour.
    const char* StockPaceToken(StockPace pace);
    StockPace StockPaceFromToken(std::string_view token);
    int StockPaceSeconds(StockPace pace);

    // The chart request for `symbol` ("MSFT", or StockIndexSymbol).
    std::string StockChartPath(const char* symbol, StockSpan span);

    // "5,842.50".
    std::string FormatQuote(double price);

    // How far `now` has moved from `start`, as "+1.25%" or "-0.50%".
    // Empty when there is no price to measure from.
    std::string FormatRangeChange(double start, double now);

    // Open, high, low and close, one a line.
    std::string StockHoverDetail(const StockBar& bar);

    // A Yahoo chart document: timestamp, open, high, low, close. A null price
    // drops that candle. Newest last, and at most StockMaxBars of them.
    std::vector<StockBar> ParseYahooChart(std::string_view json);

    // The chart document, or empty when it could not be fetched. `cancel` is a
    // GCancellable*; null waits out the timeout. Not for the sampler.
    std::string FetchChart(const char* symbol, StockSpan span, void* cancel);
}
