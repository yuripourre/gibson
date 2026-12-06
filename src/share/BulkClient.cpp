#include "BulkClient.h"

namespace Gibson
{
    TrackedChannel BulkClient::Connect(const std::string& address, uint16_t port, const std::string& fingerprint, std::string& error,
        const std::string& user) const
    {
        const std::string account = !user.empty() ? user : (m_userOf ? m_userOf(fingerprint) : std::string());
        std::unique_ptr<Channel> channel(Channel::Connect(address, port, account, m_identity, fingerprint, error));
        if (!channel)
        {
            return {};
        }
        return TrackedChannel(m_tracker, std::move(channel));
    }

    bool BulkClient::Exchange(Channel& channel, const Fields& request, Fields& reply)
    {
        return channel.WriteFrame(request) && channel.ReadFrame(reply) && !reply.empty() && reply[0] == "OK";
    }

    std::string BulkClient::ReasonOf(const Fields& reply, const std::string& fallback)
    {
        return reply.size() > 1 ? reply[1] : fallback;
    }
}
