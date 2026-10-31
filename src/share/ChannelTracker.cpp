#include "ChannelTracker.h"

namespace Gibson
{
    void ChannelTracker::Add(Channel* channel)
    {
        std::lock_guard lock(m_mutex);
        m_channels.insert(channel);
    }

    void ChannelTracker::Remove(Channel* channel)
    {
        std::lock_guard lock(m_mutex);
        m_channels.erase(channel);
    }

    void ChannelTracker::CloseAll()
    {
        std::lock_guard lock(m_mutex);
        for (Channel* channel : m_channels)
        {
            channel->Close();
        }
    }
}
