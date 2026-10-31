#include "ControlLink.h"

namespace Gibson
{
    bool ControlLink::Done() const
    {
        std::lock_guard lock(m_mutex);
        return m_done;
    }

    void ControlLink::Enqueue(Fields fields)
    {
        std::lock_guard lock(m_mutex);
        if (!m_done && m_queue.size() < MaxQueuedFrames)
        {
            m_queue.push_back(std::move(fields));
            m_wake.notify_one();
        }
    }

    bool ControlLink::Drained()
    {
        std::lock_guard lock(m_mutex);
        return m_queue.empty() || m_done;
    }

    void ControlLink::Stop()
    {
        std::lock_guard lock(m_mutex);
        m_done = true;
        m_wake.notify_all();
    }

    void ControlLink::Shut()
    {
        std::lock_guard lock(m_mutex);
        m_done = true;
        m_wake.notify_all();
        if (m_channel != nullptr)
        {
            m_channel->Close();
        }
    }

    void ControlLink::Write()
    {
        while (true)
        {
            Fields next;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [&] { return m_done || !m_queue.empty(); });
                if (m_queue.empty())
                {
                    return;
                }
                next = std::move(m_queue.front());
            }
            if (!m_channel->WriteFrame(next))
            {
                Stop();
                return;
            }
            std::lock_guard lock(m_mutex);
            if (!m_queue.empty())
            {
                m_queue.pop_front();
            }
        }
    }

    void ControlLink::Detach()
    {
        std::lock_guard lock(m_mutex);
        m_channel = nullptr;
    }
}
