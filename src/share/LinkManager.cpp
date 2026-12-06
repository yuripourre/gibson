#include "LinkManager.h"

#include <iostream>
#include <thread>

namespace Gibson
{
    void LinkManager::Dial(const std::string& fingerprint, const std::string& address, uint16_t port, std::function<void()> failed)
    {
        m_services.pool.Spawn([this, fingerprint, address, port, failed = std::move(failed)] {
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            Fields reply;
            if (channel && BulkClient::Exchange(*channel, {"CONTROL"}, reply))
            {
                Run(*channel, true);
                return;
            }
            // Say why, once per try (the table backs off between tries): "blocked by a firewall" on a door
            // is all anyone sees otherwise, and it can be ssh (a key, a host key), not a firewall.
            std::cerr << "cannot reach " << address << ":" << port << " over ssh: "
                      << (channel ? std::string("it did not answer as Gibson") : (error.empty() ? std::string("no answer") : error)) << std::endl;
            m_services.pool.Post(failed);
        });
    }

    void LinkManager::Run(Channel& channel, bool outgoing)
    {
        const std::string fingerprint = channel.PeerFingerprint();
        auto link = std::make_shared<ControlLink>(channel, outgoing);
        channel.SetIdleForever();
        if (!m_services.links.Install(fingerprint, m_identity.Fingerprint(), link))
        {
            return;
        }
        std::thread writer([link] { link->Write(); });
        m_services.pool.Post([this, fingerprint, address = channel.PeerAddress(), name = channel.PeerName(), user = channel.PeerUser()] {
            if (m_services.events.linkUp)
            {
                m_services.events.linkUp(fingerprint, address, name, user);
            }
        });
        if (m_services.stats.Watching())
        {
            link->Enqueue({"SUBSCRIBE"});
        }
        link->Enqueue({"GENERATION", std::to_string(m_folder.Generation())});

        ControlSession session{m_services, fingerprint, *link};
        Fields frame;
        while (!m_services.pool.Stopping() && channel.ReadFrame(frame))
        {
            m_router.Dispatch(session, frame);
        }

        const bool current = m_services.links.Release(fingerprint, link);
        link->Stop();
        writer.join();
        link->Detach();
        if (current)
        {
            m_services.pool.Post([this, fingerprint] {
                if (m_services.events.linkDown)
                {
                    m_services.events.linkDown(fingerprint);
                }
            });
        }
    }
}
