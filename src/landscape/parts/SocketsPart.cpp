#include "SocketsPart.h"

#include "Obelisk.h"

#include <cstdlib>

namespace Gibson
{
    void SocketsPart::Update(const SystemSnapshot& s, LandContext& context)
    {
        std::vector<std::string> ports;
        for (int port : s.listening)
        {
            ports.push_back(std::to_string(port));
        }
        AssignSlots(m_slots, ports, MaxListening);
        context.localPortPlaces.clear();
        for (size_t slot = 0; slot < m_slots.size(); ++slot)
        {
            if (!m_slots[slot].empty())
            {
                context.localPortPlaces[std::atoi(m_slots[slot].c_str())] = LocalPlatePlace(context.district, slot);
            }
        }
        m_exposed.clear();
        for (int port : s.exposed)
        {
            m_exposed.insert(std::to_string(port));
        }
        m_owners.clear();
        for (const auto& [port, owner] : s.listenerOwners)
        {
            m_owners[std::to_string(port)] = owner;
        }
        m_roams = false;
        for (const std::string& port : m_slots)
        {
            if (port.empty())
            {
                continue;
            }
            const auto found = m_owners.find(port);
            const ServiceSpec* service = PortService(context.services, std::atoi(port.c_str()), found != m_owners.end() ? &found->second : nullptr);
            m_roams = m_roams || (service != nullptr && service->roams && !service->model.empty());
        }
    }

    void SocketsPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildSockets(context.district, m_slots, m_exposed, context.dark, out, context.services, m_owners, {context.Placer(), context.now, {}});
    }
}
