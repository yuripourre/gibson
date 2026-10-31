#pragma once

// Knows every open channel, so shutdown can close them all and wake the
// threads blocked reading from them.

#include "Channel.h"

#include <memory>
#include <mutex>
#include <set>

namespace Gibson
{
    class ChannelTracker
    {
    public:
        void Add(Channel* channel);
        void Remove(Channel* channel);
        void CloseAll();

    private:
        std::mutex m_mutex;
        std::set<Channel*> m_channels;
    };

    // Tracks a channel it does not own, for the scope it lives in.
    class TrackedScope
    {
    public:
        TrackedScope(ChannelTracker& tracker, Channel& channel)
            : m_tracker{tracker}
            , m_channel{channel}
        {
            m_tracker.Add(&m_channel);
        }
        ~TrackedScope() { m_tracker.Remove(&m_channel); }
        TrackedScope(const TrackedScope&) = delete;
        TrackedScope& operator=(const TrackedScope&) = delete;

    private:
        ChannelTracker& m_tracker;
        Channel& m_channel;
    };

    // A channel that is tracked from the moment it exists until it is gone.
    class TrackedChannel
    {
    public:
        TrackedChannel() = default;
        TrackedChannel(ChannelTracker& tracker, std::unique_ptr<Channel> channel)
            : m_tracker{&tracker}
            , m_channel{std::move(channel)}
        {
            m_tracker->Add(m_channel.get());
        }
        ~TrackedChannel() { Reset(); }
        TrackedChannel(TrackedChannel&& other) noexcept
            : m_tracker{other.m_tracker}
            , m_channel{std::move(other.m_channel)}
        {
        }
        TrackedChannel& operator=(TrackedChannel&& other) noexcept
        {
            if (this != &other)
            {
                Reset();
                m_tracker = other.m_tracker;
                m_channel = std::move(other.m_channel);
            }
            return *this;
        }

        explicit operator bool() const { return m_channel != nullptr; }
        Channel& operator*() const { return *m_channel; }
        Channel* operator->() const { return m_channel.get(); }

        void Reset()
        {
            if (m_channel)
            {
                m_tracker->Remove(m_channel.get());
                m_channel.reset();
            }
        }

    private:
        ChannelTracker* m_tracker{};
        std::unique_ptr<Channel> m_channel;
    };
}
