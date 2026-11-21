#include "Stocks.h"

#include <gtest/gtest.h>

#include <string>

namespace Gibson
{
    TEST(FormatQuote, GroupsThousandsAndKeepsTwoDecimals)
    {
        EXPECT_EQ(FormatQuote(5842.5), "5,842.50");
        EXPECT_EQ(FormatQuote(12), "12.00");
        EXPECT_EQ(FormatQuote(0.5), "0.50");
        EXPECT_EQ(FormatQuote(1234567.8), "1,234,567.80");
        EXPECT_EQ(FormatQuote(-8.2), "-8.20");
    }

    TEST(FormatRangeChange, MeasuresTheMoveFromTheStart)
    {
        EXPECT_EQ(FormatRangeChange(100, 110), "+10.00%");
        EXPECT_EQ(FormatRangeChange(400, 395), "-1.25%");
        EXPECT_EQ(FormatRangeChange(10, 10), "+0.00%");
        EXPECT_EQ(FormatRangeChange(0, 10), "");
        EXPECT_EQ(FormatRangeChange(10, 10.0000001), "+0.00%");
    }

    TEST(StockHoverDetail, NamesOpenHighLowAndClose)
    {
        const StockBar bar{"2024-11-15 15:30", 1700000000, 1000, 1100, 900, 1050};
        const std::string detail = StockHoverDetail(bar);
        EXPECT_NE(detail.find("Open 1,000.00"), std::string::npos);
        EXPECT_NE(detail.find("High 1,100.00"), std::string::npos);
        EXPECT_NE(detail.find("Low 900.00"), std::string::npos);
        EXPECT_NE(detail.find("Close 1,050.00"), std::string::npos);
    }

    TEST(StockSpan, NamesTheRangeAndItsCandles)
    {
        EXPECT_EQ(StockSpanFromToken("nope"), StockSpan::Day);
        EXPECT_STREQ(StockSpanToken(StockSpan::Day), "1d");
        EXPECT_STREQ(StockInterval(StockSpan::Day), "5m");
        EXPECT_STREQ(StockInterval(StockSpan::ThreeDays), "15m");
        EXPECT_STREQ(StockInterval(StockSpan::Week), "1h");
        EXPECT_EQ(StockChartPath(StockMsftSymbol, StockSpan::Week), "/v8/finance/chart/MSFT?interval=1h&range=7d");
        EXPECT_EQ(StockPaceSeconds(StockPace::Hour), StockPaceHourSeconds);
        EXPECT_EQ(StockPaceSeconds(StockPace::Minute), StockPaceMinuteSeconds);
        EXPECT_EQ(StockPaceSeconds(StockPace::FiveSeconds), StockPaceFiveSeconds);
        EXPECT_EQ(StockPaceFromToken("5s"), StockPace::FiveSeconds);
    }

    TEST(ParseYahooChart, ReadsCandlesSkipsNullsAndSortsThem)
    {
        const char* json = R"({"chart":{"result":[{"timestamp":[1700003600,1700000000,1700007200],"indicators":{"quote":[{"open":[2,1,3],"high":[4,2,5],"low":[1.5,0.5,2.5],"close":[2.5,1.5,null]}]}}]}})";
        const std::vector<StockBar> bars = ParseYahooChart(json);
        ASSERT_EQ(bars.size(), 2u);
        EXPECT_EQ(bars[0].time, 1700000000);
        EXPECT_DOUBLE_EQ(bars[0].close, 1.5);
        EXPECT_DOUBLE_EQ(bars[0].open, 1);
        EXPECT_EQ(bars[0].date.size(), 16u);
        EXPECT_EQ(bars[1].time, 1700003600);
        EXPECT_DOUBLE_EQ(bars[1].high, 4);
        EXPECT_TRUE(ParseYahooChart("not a chart").empty());
    }

    TEST(ParseYahooChart, KeepsTheNewestBars)
    {
        std::string json = R"({"timestamp":[)";
        for (size_t i = 0; i < StockMaxBars + 1; ++i)
        {
            if (i != 0)
            {
                json += ',';
            }
            json += std::to_string(1'700'000'000 + static_cast<int>(i) * 60);
        }
        json += R"(],"open":[)";
        for (size_t i = 0; i < StockMaxBars + 1; ++i)
        {
            if (i != 0)
            {
                json += ',';
            }
            json += "1";
        }
        json += R"(],"high":[)";
        for (size_t i = 0; i < StockMaxBars + 1; ++i)
        {
            if (i != 0)
            {
                json += ',';
            }
            json += "2";
        }
        json += R"(],"low":[)";
        for (size_t i = 0; i < StockMaxBars + 1; ++i)
        {
            if (i != 0)
            {
                json += ',';
            }
            json += "0.5";
        }
        json += R"(],"close":[)";
        for (size_t i = 0; i < StockMaxBars + 1; ++i)
        {
            if (i != 0)
            {
                json += ',';
            }
            json += std::to_string(i);
        }
        json += "]}";
        const std::vector<StockBar> bars = ParseYahooChart(json);
        ASSERT_EQ(bars.size(), StockMaxBars);
        EXPECT_EQ(bars.front().time, 1'700'000'000 + 60);
        EXPECT_DOUBLE_EQ(bars.back().close, static_cast<double>(StockMaxBars));
    }
}
