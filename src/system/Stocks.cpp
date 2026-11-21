#include "Stocks.h"

#include <gio/gio.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>

namespace Gibson
{
    namespace
    {
        constexpr int HttpOk = 200;
        constexpr int HttpMoved = 301;
        constexpr int HttpFound = 302;
        constexpr int HttpSeeOther = 303;
        constexpr int HttpTemporary = 307;
        constexpr int HttpPermanent = 308;
        constexpr size_t ReadBufferBytes = 8192;

        std::string_view Trim(std::string_view text)
        {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
            {
                text.remove_suffix(1);
            }
            return text;
        }

        struct HttpResult
        {
            bool cancelled{};
            int code{};
            std::string body;
            std::string location;
        };

        bool Redirect(int code)
        {
            return code == HttpMoved || code == HttpFound || code == HttpSeeOther || code == HttpTemporary || code == HttpPermanent;
        }

        std::string HeaderValue(const std::string& head, const char* name)
        {
            const std::string key = std::string(name) + ":";
            size_t at = 0;
            while (at < head.size())
            {
                const size_t end = head.find("\r\n", at);
                const size_t stop = end == std::string::npos ? head.size() : end;
                const std::string line = head.substr(at, stop - at);
                at = stop + 2;
                if (line.size() >= key.size() && g_ascii_strncasecmp(line.c_str(), key.c_str(), static_cast<gsize>(key.size())) == 0)
                {
                    return std::string(Trim(std::string_view(line).substr(key.size())));
                }
                if (end == std::string::npos)
                {
                    break;
                }
            }
            return {};
        }

        std::optional<std::string> DecodeChunks(const std::string& encoded)
        {
            std::string out;
            size_t at = 0;
            while (at < encoded.size())
            {
                const size_t lineEnd = encoded.find("\r\n", at);
                if (lineEnd == std::string::npos)
                {
                    return std::nullopt;
                }
                std::string sizeText = encoded.substr(at, lineEnd - at);
                const size_t semi = sizeText.find(';');
                if (semi != std::string::npos)
                {
                    sizeText.resize(semi);
                }
                char* end = nullptr;
                const unsigned long size = std::strtoul(sizeText.c_str(), &end, 16);
                if (end == sizeText.c_str())
                {
                    return std::nullopt;
                }
                at = lineEnd + 2;
                if (size == 0)
                {
                    return out;
                }
                if (at + size > encoded.size())
                {
                    return std::nullopt;
                }
                out.append(encoded, at, size);
                at += size;
                if (at + 2 > encoded.size() || encoded[at] != '\r' || encoded[at + 1] != '\n')
                {
                    return std::nullopt;
                }
                at += 2;
            }
            return std::nullopt;
        }

        // `https://host[:port]/path`, or a path on `currentHost`.
        bool NextTarget(const std::string& location, std::string& host, uint16_t& port, std::string& path)
        {
            if (location.empty())
            {
                return false;
            }
            if (location.front() == '/')
            {
                path = location;
                return true;
            }
            constexpr std::string_view Https = "https://";
            if (location.compare(0, Https.size(), Https) != 0)
            {
                return false;
            }
            const size_t start = Https.size();
            const size_t slash = location.find('/', start);
            std::string authority = slash == std::string::npos ? location.substr(start) : location.substr(start, slash - start);
            path = slash == std::string::npos ? "/" : location.substr(slash);
            port = StockQuotePort;
            const size_t colon = authority.rfind(':');
            if (colon != std::string::npos)
            {
                const int parsed = std::atoi(authority.c_str() + colon + 1);
                if (parsed <= 0 || parsed > 65535)
                {
                    return false;
                }
                port = static_cast<uint16_t>(parsed);
                authority.resize(colon);
            }
            if (authority.empty())
            {
                return false;
            }
            host = std::move(authority);
            return true;
        }

        HttpResult HttpGet(const std::string& host, uint16_t port, const std::string& path, GCancellable* cancel)
        {
            HttpResult result;
            g_autoptr(GError) error = nullptr;
            g_autoptr(GSocketClient) client = g_socket_client_new();
            g_socket_client_set_tls(client, TRUE);
            g_socket_client_set_timeout(client, StockFetchTimeoutSeconds);
            g_autoptr(GSocketConnectable) address = g_network_address_new(host.c_str(), port);
            g_autoptr(GSocketConnection) connection = g_socket_client_connect(client, address, cancel, &error);
            if (connection == nullptr)
            {
                result.cancelled = g_cancellable_is_cancelled(cancel) || (error != nullptr && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED));
                if (!result.cancelled)
                {
                    std::cerr << "stocks: " << (error != nullptr ? error->message : "cannot reach the quotes") << std::endl;
                }
                return result;
            }
            g_socket_set_timeout(g_socket_connection_get_socket(connection), StockFetchTimeoutSeconds);

            const std::string authority = port == StockQuotePort ? host : host + ":" + std::to_string(port);
            const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + authority + "\r\nUser-Agent: " + StockUserAgent +
                "\r\nAccept: text/csv,*/*\r\nConnection: close\r\n\r\n";
            GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
            if (!g_output_stream_write_all(out, request.data(), request.size(), nullptr, cancel, &error))
            {
                result.cancelled = g_cancellable_is_cancelled(cancel) || (error != nullptr && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED));
                if (!result.cancelled)
                {
                    std::cerr << "stocks: " << (error != nullptr ? error->message : "cannot ask for the quotes") << std::endl;
                }
                return result;
            }

            GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
            std::string response;
            char buffer[ReadBufferBytes];
            while (response.size() < StockMaxBytes)
            {
                const gssize read = g_input_stream_read(in, buffer, sizeof(buffer), cancel, &error);
                if (read < 0)
                {
                    result.cancelled = g_cancellable_is_cancelled(cancel) || (error != nullptr && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED));
                    if (!result.cancelled)
                    {
                        std::cerr << "stocks: " << (error != nullptr ? error->message : "the quotes stopped") << std::endl;
                    }
                    return result;
                }
                if (read == 0)
                {
                    break;
                }
                response.append(buffer, static_cast<size_t>(read));
            }
            if (response.size() >= StockMaxBytes)
            {
                std::cerr << "stocks: the quote file is too large" << std::endl;
                return result;
            }

            const size_t split = response.find("\r\n\r\n");
            if (split == std::string::npos)
            {
                std::cerr << "stocks: the quote server sent no header" << std::endl;
                return result;
            }
            const std::string head = response.substr(0, split);
            std::string body = response.substr(split + 4);
            const size_t lineEnd = head.find("\r\n");
            const std::string status = lineEnd == std::string::npos ? head : head.substr(0, lineEnd);
            const size_t space = status.find(' ');
            result.code = space == std::string::npos ? 0 : std::atoi(status.c_str() + space + 1);
            result.location = HeaderValue(head, "Location");

            const std::string encoding = HeaderValue(head, "Transfer-Encoding");
            if (g_ascii_strcasecmp(encoding.c_str(), "chunked") == 0)
            {
                const std::optional<std::string> decoded = DecodeChunks(body);
                if (!decoded)
                {
                    std::cerr << "stocks: the quote file was cut off" << std::endl;
                    result.code = 0;
                    return result;
                }
                body = *decoded;
            }
            else
            {
                const std::string lengthText = HeaderValue(head, "Content-Length");
                if (!lengthText.empty())
                {
                    char* end = nullptr;
                    const long length = std::strtol(lengthText.c_str(), &end, 10);
                    if (end == lengthText.c_str() || length < 0)
                    {
                        result.code = 0;
                        return result;
                    }
                    if (static_cast<size_t>(length) > body.size())
                    {
                        std::cerr << "stocks: the quote file was cut off" << std::endl;
                        result.code = 0;
                        return result;
                    }
                    body.resize(static_cast<size_t>(length));
                }
            }
            result.body = std::move(body);
            return result;
        }
    }

    std::string FormatQuote(double price)
    {
        char raw[32];
        std::snprintf(raw, sizeof(raw), "%.2f", price);
        std::string digits = raw;
        const size_t dot = digits.find('.');
        std::string whole = dot == std::string::npos ? digits : digits.substr(0, dot);
        const std::string fraction = dot == std::string::npos ? "" : digits.substr(dot);
        const bool negative = !whole.empty() && whole.front() == '-';
        if (negative)
        {
            whole.erase(whole.begin());
        }
        std::string grouped;
        for (size_t i = 0; i < whole.size(); ++i)
        {
            if (i > 0 && (whole.size() - i) % 3 == 0)
            {
                grouped += ',';
            }
            grouped += whole[i];
        }
        return (negative ? "-" : "") + grouped + fraction;
    }

    std::string FormatRangeChange(double start, double now)
    {
        constexpr double PercentScale = 100;
        if (!std::isfinite(start) || !std::isfinite(now) || start == 0)
        {
            return {};
        }
        char raw[32];
        std::snprintf(raw, sizeof(raw), "%.2f", (now - start) / start * PercentScale);
        std::string text = raw;
        if (text == "-0.00")
        {
            text = "0.00";
        }
        if (text.empty() || text.front() != '-')
        {
            text.insert(text.begin(), '+');
        }
        return text + "%";
    }

    const char* StockSpanToken(StockSpan span)
    {
        switch (span)
        {
            case StockSpan::ThreeDays:
                return "3d";
            case StockSpan::Week:
                return "7d";
            case StockSpan::Day:
                return "1d";
        }
        return "1d";
    }

    StockSpan StockSpanFromToken(std::string_view token)
    {
        if (token == "3d")
        {
            return StockSpan::ThreeDays;
        }
        if (token == "7d")
        {
            return StockSpan::Week;
        }
        return StockSpan::Day;
    }

    const char* StockInterval(StockSpan span)
    {
        switch (span)
        {
            case StockSpan::ThreeDays:
                return "15m";
            case StockSpan::Week:
                return "1h";
            case StockSpan::Day:
                return "5m";
        }
        return "5m";
    }

    const char* StockPaceToken(StockPace pace)
    {
        switch (pace)
        {
            case StockPace::Minute:
                return "1m";
            case StockPace::FiveSeconds:
                return "5s";
            case StockPace::Hour:
                return "1h";
        }
        return "1h";
    }

    StockPace StockPaceFromToken(std::string_view token)
    {
        if (token == "1m")
        {
            return StockPace::Minute;
        }
        if (token == "5s")
        {
            return StockPace::FiveSeconds;
        }
        return StockPace::Hour;
    }

    int StockPaceSeconds(StockPace pace)
    {
        switch (pace)
        {
            case StockPace::Minute:
                return StockPaceMinuteSeconds;
            case StockPace::FiveSeconds:
                return StockPaceFiveSeconds;
            case StockPace::Hour:
                return StockPaceHourSeconds;
        }
        return StockPaceHourSeconds;
    }

    std::string StockChartPath(const char* symbol, StockSpan span)
    {
        return std::string("/v8/finance/chart/") + symbol + "?interval=" + StockInterval(span) + "&range=" + StockSpanToken(span);
    }

    std::string StockHoverDetail(const StockBar& bar)
    {
        return "Open " + FormatQuote(bar.open) + "\nHigh " + FormatQuote(bar.high) + "\nLow " + FormatQuote(bar.low) + "\nClose " + FormatQuote(bar.close);
    }

    namespace
    {
        std::string FormatBarTime(int64_t seconds)
        {
            g_autoptr(GDateTime) time = g_date_time_new_from_unix_local(seconds);
            if (time == nullptr)
            {
                return {};
            }
            g_autofree char* text = g_date_time_format(time, "%Y-%m-%d %H:%M");
            return text != nullptr ? text : std::string{};
        }

        // The numbers inside `"key": [ ... ]`, with a quiet NaN for null.
        std::optional<std::vector<double>> ReadNumbers(std::string_view json, std::string_view key)
        {
            const std::string pattern = std::string("\"") + std::string(key) + "\"";
            size_t at = 0;
            size_t body = std::string_view::npos;
            while ((at = json.find(pattern, at)) != std::string_view::npos)
            {
                size_t i = at + pattern.size();
                while (i < json.size() && (json[i] == ' ' || json[i] == '\n' || json[i] == '\r' || json[i] == '\t'))
                {
                    ++i;
                }
                if (i < json.size() && json[i] == ':')
                {
                    ++i;
                    while (i < json.size() && (json[i] == ' ' || json[i] == '\n' || json[i] == '\r' || json[i] == '\t'))
                    {
                        ++i;
                    }
                    if (i < json.size() && json[i] == '[')
                    {
                        body = i + 1;
                        break;
                    }
                }
                at += pattern.size();
            }
            if (body == std::string_view::npos)
            {
                return std::nullopt;
            }
            std::vector<double> values;
            size_t i = body;
            while (i < json.size() && json[i] != ']')
            {
                while (i < json.size() && (json[i] == ' ' || json[i] == '\n' || json[i] == '\r' || json[i] == '\t' || json[i] == ','))
                {
                    ++i;
                }
                if (i >= json.size() || json[i] == ']')
                {
                    break;
                }
                if (json.compare(i, 4, "null") == 0)
                {
                    values.push_back(std::numeric_limits<double>::quiet_NaN());
                    i += 4;
                    continue;
                }
                const std::string tail(json.substr(i, 64));
                char* end = nullptr;
                const double value = std::strtod(tail.c_str(), &end);
                if (end == tail.c_str())
                {
                    return std::nullopt;
                }
                values.push_back(value);
                i += static_cast<size_t>(end - tail.c_str());
            }
            return values;
        }
    }

    std::vector<StockBar> ParseYahooChart(std::string_view json)
    {
        const auto times = ReadNumbers(json, "timestamp");
        const auto open = ReadNumbers(json, "open");
        const auto high = ReadNumbers(json, "high");
        const auto low = ReadNumbers(json, "low");
        const auto close = ReadNumbers(json, "close");
        if (!times || !open || !high || !low || !close)
        {
            return {};
        }
        const size_t count = std::min({times->size(), open->size(), high->size(), low->size(), close->size()});
        std::vector<StockBar> bars;
        for (size_t i = 0; i < count; ++i)
        {
            if (!std::isfinite((*times)[i]) || !std::isfinite((*open)[i]) || !std::isfinite((*high)[i]) || !std::isfinite((*low)[i]) || !std::isfinite((*close)[i]))
            {
                continue;
            }
            StockBar bar;
            bar.time = static_cast<int64_t>((*times)[i]);
            bar.date = FormatBarTime(bar.time);
            bar.open = (*open)[i];
            bar.high = (*high)[i];
            bar.low = (*low)[i];
            bar.close = (*close)[i];
            bars.push_back(std::move(bar));
        }
        std::stable_sort(bars.begin(), bars.end(), [](const StockBar& a, const StockBar& b) { return a.time < b.time; });
        if (bars.size() > StockMaxBars)
        {
            bars.erase(bars.begin(), bars.end() - static_cast<std::ptrdiff_t>(StockMaxBars));
        }
        return bars;
    }

    std::string FetchChart(const char* symbol, StockSpan span, void* cancel)
    {
        auto* cancellable = static_cast<GCancellable*>(cancel);
        std::string host = StockChartHost;
        std::string path = StockChartPath(symbol, span);
        uint16_t port = StockQuotePort;
        for (int hop = 0; hop <= StockMaxRedirects; ++hop)
        {
            const HttpResult result = HttpGet(host, port, path, cancellable);
            if (result.cancelled)
            {
                return {};
            }
            if (result.code == HttpOk)
            {
                return result.body;
            }
            if (!Redirect(result.code) || hop == StockMaxRedirects || !NextTarget(result.location, host, port, path))
            {
                if (result.code != 0)
                {
                    std::cerr << "stocks: " << host << " answered " << result.code << std::endl;
                }
                return {};
            }
        }
        return {};
    }
}
