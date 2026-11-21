#include "StocksFeed.h"

#include "AppContext.h"
#include "Config.h"
#include "FrameLoop.h"

#include <gio/gio.h>

#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>
#include <utility>

namespace Gibson
{
    namespace
    {
        struct Hub
        {
            std::mutex mu;
            std::condition_variable cv;
            bool stop{false};
            bool refresh{false};
            uint64_t generation{1};
            StockSpan span{StockSpan::Day};
            int paceSeconds{StockPaceHourSeconds};
            StocksFeed* feed{};
            GCancellable* cancel{g_cancellable_new()};

            ~Hub() { g_object_unref(cancel); }
        };

        struct Delivery
        {
            std::shared_ptr<Hub> hub;
            uint64_t generation{};
            StockCharts charts;
        };

        StockCharts FetchCharts(StockSpan span, GCancellable* cancel)
        {
            StockCharts charts;
            const std::string index = FetchChart(StockIndexSymbol, span, cancel);
            if (g_cancellable_is_cancelled(cancel))
            {
                return {};
            }
            if (!index.empty())
            {
                charts.index = ParseYahooChart(index);
            }
            const std::string msft = FetchChart(StockMsftSymbol, span, cancel);
            if (g_cancellable_is_cancelled(cancel))
            {
                return {};
            }
            if (!msft.empty())
            {
                charts.msft = ParseYahooChart(msft);
            }
            return charts;
        }

        void FetchLoop(const std::shared_ptr<Hub>& hub, uint64_t generation)
        {
            StockCharts last;
            StockSpan lastSpan = StockSpan::Day;
            bool haveSpan = false;
            while (true)
            {
                StockSpan span = StockSpan::Day;
                int pace = StockPaceHourSeconds;
                {
                    std::lock_guard lock(hub->mu);
                    if (hub->stop || hub->generation != generation)
                    {
                        return;
                    }
                    span = hub->span;
                    pace = hub->paceSeconds;
                    hub->refresh = false;
                }
                if (!haveSpan || span != lastSpan)
                {
                    last = {};
                    lastSpan = span;
                    haveSpan = true;
                }
                StockCharts next = FetchCharts(span, hub->cancel);
                if (g_cancellable_is_cancelled(hub->cancel))
                {
                    return;
                }
                {
                    std::lock_guard lock(hub->mu);
                    if (hub->stop || hub->generation != generation)
                    {
                        return;
                    }
                    if (hub->span != span)
                    {
                        continue;
                    }
                    // A failed side keeps what it showed, until the range changes.
                    if (next.index.empty())
                    {
                        next.index = last.index;
                    }
                    if (next.msft.empty())
                    {
                        next.msft = last.msft;
                    }
                }
                if (!next.empty() && next != last)
                {
                    last = next;
                    auto* delivery = new Delivery{hub, generation, last};
                    const guint id = g_idle_add(
                        [](gpointer data) -> gboolean {
                            std::unique_ptr<Delivery> held(static_cast<Delivery*>(data));
                            StocksFeed* feed = nullptr;
                            {
                                std::lock_guard lock(held->hub->mu);
                                if (!held->hub->stop && held->hub->generation == held->generation)
                                {
                                    feed = held->hub->feed;
                                }
                            }
                            if (feed != nullptr)
                            {
                                feed->Show(std::move(held->charts));
                            }
                            return G_SOURCE_REMOVE;
                        },
                        delivery);
                    if (id == 0)
                    {
                        delete delivery;
                    }
                }
                std::unique_lock lock(hub->mu);
                if (hub->cv.wait_for(lock, std::chrono::seconds(pace), [&] {
                        return hub->stop || hub->generation != generation || hub->refresh || hub->span != span || hub->paceSeconds != pace;
                    }))
                {
                    if (hub->stop || hub->generation != generation)
                    {
                        return;
                    }
                }
            }
        }
    }

    struct StocksFeed::Impl
    {
        AppContext& app;
        std::shared_ptr<Hub> hub;
        std::thread thread;
        bool on{};

        explicit Impl(AppContext& app)
            : app{app}
        {
        }
    };

    StocksFeed::StocksFeed(AppContext& app)
        : m_impl{std::make_unique<Impl>(app)}
    {
    }

    StocksFeed::~StocksFeed()
    {
        SetOn(false);
    }

    void StocksFeed::Show(StockCharts charts)
    {
        if (charts.empty())
        {
            return;
        }
        m_impl->app.landscape.SetStocks(std::move(charts));
        if (m_impl->app.frames != nullptr)
        {
            m_impl->app.frames->Ambient();
            m_impl->app.frames->Invalidate();
        }
    }

    void StocksFeed::Wake(bool clear)
    {
        if (m_impl->hub)
        {
            {
                std::lock_guard lock(m_impl->hub->mu);
                m_impl->hub->span = StockSpanFromToken(m_impl->app.config.stockSpan);
                m_impl->hub->paceSeconds = StockPaceSeconds(StockPaceFromToken(m_impl->app.config.stockPace));
                m_impl->hub->refresh = true;
            }
            m_impl->hub->cv.notify_all();
        }
        if (clear)
        {
            m_impl->app.landscape.SetStocks({});
            if (m_impl->app.frames != nullptr)
            {
                m_impl->app.frames->Invalidate();
            }
        }
    }

    void StocksFeed::SetOn(bool on)
    {
        if (on == m_impl->on && (on || !m_impl->thread.joinable()))
        {
            return;
        }
        if (m_impl->hub)
        {
            {
                std::lock_guard lock(m_impl->hub->mu);
                m_impl->hub->stop = true;
                ++m_impl->hub->generation;
                m_impl->hub->feed = nullptr;
                g_cancellable_cancel(m_impl->hub->cancel);
            }
            m_impl->hub->cv.notify_all();
            if (m_impl->thread.joinable())
            {
                m_impl->thread.join();
            }
            m_impl->hub.reset();
        }
        m_impl->on = on;
        if (!on)
        {
            m_impl->app.landscape.SetStocks({});
            if (m_impl->app.frames != nullptr)
            {
                m_impl->app.frames->Invalidate();
            }
            return;
        }
        m_impl->hub = std::make_shared<Hub>();
        m_impl->hub->feed = this;
        m_impl->hub->span = StockSpanFromToken(m_impl->app.config.stockSpan);
        m_impl->hub->paceSeconds = StockPaceSeconds(StockPaceFromToken(m_impl->app.config.stockPace));
        const std::shared_ptr<Hub> hub = m_impl->hub;
        const uint64_t generation = hub->generation;
        m_impl->thread = std::thread([hub, generation] { FetchLoop(hub, generation); });
    }

    void StocksFeed::SetSpan(StockSpan span)
    {
        const std::string token = StockSpanToken(span);
        if (m_impl->app.config.stockSpan == token)
        {
            return;
        }
        m_impl->app.config.stockSpan = token;
        if (!Config::SaveStockSpan(token))
        {
            std::cerr << "cannot save stocks-range to gibson.conf; it holds until Gibson restarts" << std::endl;
        }
        Wake(true);
    }

    void StocksFeed::SetPace(StockPace pace)
    {
        const std::string token = StockPaceToken(pace);
        if (m_impl->app.config.stockPace == token)
        {
            return;
        }
        m_impl->app.config.stockPace = token;
        if (!Config::SaveStockPace(token))
        {
            std::cerr << "cannot save stocks-pace to gibson.conf; it holds until Gibson restarts" << std::endl;
        }
        Wake(false);
    }

    void StocksFeed::Refresh()
    {
        if (!m_impl->on)
        {
            return;
        }
        Wake(false);
    }
}
