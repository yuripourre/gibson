#pragma once

// The commands this computer shows to the ones paired with it: set from the
// main thread, read by whichever worker answers a CMDS request.

#include "Peer.h"

#include <mutex>
#include <vector>

namespace Gibson
{
    class SharedCommandBook
    {
    public:
        // True when the list is not the one already held.
        bool Set(std::vector<PeerCommand> commands)
        {
            std::lock_guard lock(m_mutex);
            if (commands == m_commands)
            {
                return false;
            }
            m_commands = std::move(commands);
            return true;
        }

        std::vector<PeerCommand> Get() const
        {
            std::lock_guard lock(m_mutex);
            return m_commands;
        }

    private:
        mutable std::mutex m_mutex;
        std::vector<PeerCommand> m_commands;
    };

    // Whether `id` is made only of what a world object's id is made of.
    bool ValidCommandId(const std::string& id);
}
