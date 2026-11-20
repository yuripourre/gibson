// Live pictures of other apps' windows on Windows, where no compositor hands
// them out: one worker thread asks for each wanted window's picture
// (PrintWindow, which DWM draws even for GPU-drawn windows), scales it down
// as the Linux streams do, and hands over only pictures that changed. A window
// that keeps changing is pictured 5 times a second; one that stays the same,
// less and less often down to every 2 seconds, and at once again when it
// moves, is retitled or comes to the front. Capturing never takes more than a
// tenth of the time. With nothing wanted (paused, or nothing in view) the
// thread sleeps.
//
// A window that is gone, or whose picture cannot be had (an elevated app, or
// one that asked not to be captured), ends its stream.

#include "WindowStreams.h"

#include "CaptureSchedule.h"
#include "WinEvents.h"
#include "win/TopWindows.h"

#include <dwmapi.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <thread>

namespace Gibson
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        constexpr int MaxFailures = 3;

        HWND Handle(uint64_t id)
        {
            return reinterpret_cast<HWND>(static_cast<uintptr_t>(id));
        }

        uint64_t Hash(const std::vector<uint8_t>& bytes)
        {
            uint64_t hash = 1469598103934665603ull;
            for (const uint8_t byte : bytes)
            {
                hash = (hash ^ byte) * 1099511628211ull;
            }
            return hash;
        }

        bool AllBlack(const ThumbImage& image)
        {
            for (size_t i = 0; i + 2 < image.rgba.size(); i += 4)
            {
                if (image.rgba[i] != 0 || image.rgba[i + 1] != 0 || image.rgba[i + 2] != 0)
                {
                    return false;
                }
            }
            return true;
        }

        // A reused 32-bit top-down DIB the windows are drawn into.
        class Canvas
        {
        public:
            Canvas()
                : m_dc{CreateCompatibleDC(nullptr)}
            {
            }
            ~Canvas()
            {
                Release();
                DeleteDC(m_dc);
            }
            Canvas(const Canvas&) = delete;
            Canvas& operator=(const Canvas&) = delete;

            bool Fit(int width, int height)
            {
                if (width == m_width && height == m_height && m_bitmap != nullptr)
                {
                    return true;
                }
                Release();
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = width;
                info.bmiHeader.biHeight = -height;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                m_bitmap = CreateDIBSection(m_dc, &info, DIB_RGB_COLORS, &m_bits, nullptr, 0);
                if (m_bitmap == nullptr)
                {
                    return false;
                }
                m_previous = SelectObject(m_dc, m_bitmap);
                m_width = width;
                m_height = height;
                return true;
            }

            HDC Dc() const { return m_dc; }
            const uint8_t* Bits() const { return static_cast<const uint8_t*>(m_bits); }
            size_t Size() const { return static_cast<size_t>(m_width) * m_height * 4; }

        private:
            void Release()
            {
                if (m_bitmap != nullptr)
                {
                    SelectObject(m_dc, m_previous);
                    DeleteObject(m_bitmap);
                    m_bitmap = nullptr;
                }
                m_width = m_height = 0;
            }

            HDC m_dc{};
            HBITMAP m_bitmap{};
            HGDIOBJ m_previous{};
            void* m_bits{};
            int m_width{}, m_height{};
        };
    }

    struct WindowStreams::Stream
    {
        uint64_t id{};
    };

    struct WindowStreams::Capture
    {
        struct Window
        {
            Clock::time_point due{};
            int delayMs{CaptureSchedule::FastestMs};
            uint64_t hash{};
            int failures{};
        };

        WindowStreams* owner{};
        std::thread thread;
        std::mutex mutex;
        std::condition_variable wake;
        bool quit{};
        // Between the main thread and the worker.
        std::vector<uint64_t> wanted;
        std::vector<uint64_t> poked;
        int events{};

        void Run();
        // Returns whether its stream goes on.
        bool Take(uint64_t id, Window& window, Canvas& canvas);
    };

    void WindowStreams::Capture::Run()
    {
        PhysicalPixels physical;
        Canvas canvas;
        std::map<uint64_t, Window> windows;
        std::unique_lock lock{mutex};
        while (!quit)
        {
            if (wanted.empty())
            {
                windows.clear();
                wake.wait(lock, [&] { return quit || !wanted.empty(); });
                continue;
            }
            const Clock::time_point now = Clock::now();
            for (const uint64_t id : poked)
            {
                if (const auto found = windows.find(id); found != windows.end())
                {
                    found->second.due = now;
                    found->second.delayMs = CaptureSchedule::FastestMs;
                }
            }
            poked.clear();
            const std::vector<uint64_t> ids = wanted;
            std::erase_if(windows, [&](const auto& entry) { return std::find(ids.begin(), ids.end(), entry.first) == ids.end(); });

            // Picture what is due, without holding the lock.
            Clock::time_point next = now + std::chrono::milliseconds(CaptureSchedule::SlowestMs);
            lock.unlock();
            std::vector<uint64_t> ended;
            for (const uint64_t id : ids)
            {
                Window& window = windows[id];
                if (window.due <= Clock::now() && !Take(id, window, canvas))
                {
                    ended.push_back(id);
                    continue;
                }
                next = std::min(next, window.due);
            }
            lock.lock();
            for (const uint64_t id : ended)
            {
                std::erase(wanted, id);
                windows.erase(id);
            }
            if (!quit && !wanted.empty())
            {
                wake.wait_until(lock, next, [&] { return quit || !poked.empty(); });
            }
        }
    }

    bool WindowStreams::Capture::Take(uint64_t id, Window& window, Canvas& canvas)
    {
        const HWND handle = Handle(id);
        if (!IsWindow(handle))
        {
            owner->DeliverEnded(id);
            return false;
        }
        // Minimized or not answering: keep its last picture and look again later.
        if (IsIconic(handle) || IsHungAppWindow(handle))
        {
            window.due = Clock::now() + std::chrono::milliseconds(CaptureSchedule::SlowestMs);
            return true;
        }
        const Clock::time_point started = Clock::now();
        RECT bounds{};
        RECT frame{};
        GetWindowRect(handle, &bounds);
        if (FAILED(DwmGetWindowAttribute(handle, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
        {
            frame = bounds;
        }
        const int width = bounds.right - bounds.left;
        const int height = bounds.bottom - bounds.top;
        std::shared_ptr<ThumbImage> image;
        if (width > 0 && height > 0 && canvas.Fit(width, height) && PrintWindow(handle, canvas.Dc(), PW_RENDERFULLCONTENT))
        {
            GdiFlush();
            // Without the invisible resize borders around it.
            const FrameCrop crop{static_cast<int>(frame.left - bounds.left), static_cast<int>(frame.top - bounds.top),
                static_cast<int>(frame.right - frame.left), static_cast<int>(frame.bottom - frame.top)};
            image = ScaleWindowFrame(canvas.Bits(), canvas.Size(), width * 4, width, height, crop, false);
        }
        const int tookMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count());
        if (image == nullptr || AllBlack(*image))
        {
            if (++window.failures >= MaxFailures)
            {
                owner->DeliverEnded(id);
                return false;
            }
            window.due = Clock::now() + std::chrono::milliseconds(CaptureSchedule::WithinBudgetMs(CaptureSchedule::SlowestMs, tookMs));
            return true;
        }
        window.failures = 0;
        const uint64_t hash = Hash(image->rgba);
        const bool changed = hash != window.hash;
        window.hash = hash;
        if (changed)
        {
            owner->Deliver(id, std::move(image));
        }
        window.delayMs = CaptureSchedule::NextDelayMs(window.delayMs, changed);
        window.due = Clock::now() + std::chrono::milliseconds(CaptureSchedule::WithinBudgetMs(window.delayMs, tookMs));
        return true;
    }

    WindowStreams::WindowStreams(FrameHandler frame, EndedHandler ended, int maxPixels)
        : m_frame{std::move(frame)}
        , m_ended{std::move(ended)}
        , m_maxPixels{maxPixels}
        , m_capture{std::make_unique<Capture>()}
    {
        m_capture->owner = this;
    }

    WindowStreams::~WindowStreams()
    {
        SetWanted({});
        if (m_capture->thread.joinable())
        {
            {
                std::lock_guard lock{m_capture->mutex};
                m_capture->quit = true;
            }
            m_capture->wake.notify_all();
            m_capture->thread.join();
        }
        std::lock_guard lock{m_mutex};
        if (m_drain)
        {
            g_source_remove(m_drain);
            m_drain = 0;
        }
    }

    void WindowStreams::SetWanted(const std::vector<uint64_t>& ids)
    {
        const std::set<uint64_t> wanted{ids.begin(), ids.end()};
        std::erase_if(m_gone, [&](uint64_t id) { return wanted.count(id) == 0; });
        std::erase_if(m_streams, [&](const auto& entry) { return wanted.count(entry.first) == 0; });
        for (const uint64_t id : wanted)
        {
            if (m_streams.count(id) == 0 && m_gone.count(id) == 0)
            {
                auto stream = std::make_shared<Stream>();
                stream->id = id;
                m_streams[id] = std::move(stream);
            }
        }
        std::vector<uint64_t> live;
        for (const auto& [id, stream] : m_streams)
        {
            live.push_back(id);
        }

        // A window that moved, changed title or came to the front is pictured at once.
        if (!live.empty() && m_capture->events == 0)
        {
            m_capture->events = WinEvents::Get().Subscribe([capture = m_capture.get()](DWORD event, HWND window) {
                if (event != EVENT_OBJECT_NAMECHANGE && event != EVENT_OBJECT_LOCATIONCHANGE && event != EVENT_SYSTEM_FOREGROUND &&
                    event != EVENT_SYSTEM_MINIMIZEEND)
                {
                    return;
                }
                const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(window));
                {
                    std::lock_guard lock{capture->mutex};
                    if (std::find(capture->wanted.begin(), capture->wanted.end(), id) == capture->wanted.end())
                    {
                        return;
                    }
                    capture->poked.push_back(id);
                }
                capture->wake.notify_all();
            });
        }
        else if (live.empty() && m_capture->events != 0)
        {
            WinEvents::Get().Unsubscribe(m_capture->events);
            m_capture->events = 0;
        }

        {
            std::lock_guard lock{m_capture->mutex};
            m_capture->wanted = live;
        }
        if (!live.empty() && !m_capture->thread.joinable())
        {
            m_capture->thread = std::thread{[capture = m_capture.get()] { capture->Run(); }};
        }
        m_capture->wake.notify_all();
    }

    void WindowStreams::OnStreamGone(uint64_t id)
    {
        if (m_streams.erase(id) == 0)
        {
            return;
        }
        m_gone.insert(id);
        m_ended(id);
    }

    void WindowStreams::Deliver(uint64_t id, std::shared_ptr<ThumbImage> image)
    {
        std::lock_guard lock{m_mutex};
        m_latest[id] = std::move(image);
        ScheduleDrain();
    }

    void WindowStreams::DeliverEnded(uint64_t id)
    {
        std::lock_guard lock{m_mutex};
        m_endedIds.insert(id);
        ScheduleDrain();
    }

    void WindowStreams::ScheduleDrain()
    {
        if (m_drain == 0)
        {
            m_drain = g_idle_add(
                [](gpointer data) -> gboolean {
                    static_cast<WindowStreams*>(data)->Drain();
                    return G_SOURCE_REMOVE;
                },
                this);
        }
    }

    void WindowStreams::Drain()
    {
        std::map<uint64_t, std::shared_ptr<ThumbImage>> latest;
        std::set<uint64_t> ended;
        {
            std::lock_guard lock{m_mutex};
            m_drain = 0;
            latest.swap(m_latest);
            ended.swap(m_endedIds);
        }
        for (auto& [id, image] : latest)
        {
            // It may have been closed while the picture waited here.
            if (m_streams.count(id) != 0)
            {
                m_frame(id, std::move(image));
            }
        }
        for (const uint64_t id : ended)
        {
            OnStreamGone(id);
        }
    }
}
