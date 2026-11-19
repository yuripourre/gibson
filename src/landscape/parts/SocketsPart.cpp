#include "SocketsPart.h"

#include "Obelisk.h"

namespace Gibson
{
    void SocketsPart::Update(const SystemSnapshot& s, LandContext&)
    {
        std::vector<std::string> ports;
        for (int port : s.listening)
        {
            ports.push_back(std::to_string(port));
        }
        AssignSlots(m_slots, ports, MaxListening);
        m_exposed.clear();
        for (int port : s.exposed)
        {
            m_exposed.insert(std::to_string(port));
        }
        m_holders.clear();
        for (const auto& [port, owner] : s.listenerOwners)
        {
            if (std::string text = HolderText(owner); !text.empty())
            {
                m_holders[std::to_string(port)] = std::move(text);
            }
        }
    }

    void SocketsPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildSockets(context.district, m_slots, m_exposed, context.dark, out, context.services, m_holders);
    }
}
