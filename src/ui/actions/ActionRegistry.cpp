#include "ActionRegistry.h"

namespace Gibson
{
    bool ActionRegistry::Add(std::string name, ActionHandler handler)
    {
        if (!handler)
        {
            return false;
        }
        return m_handlers.emplace(std::move(name), std::move(handler)).second;
    }

    bool ActionRegistry::Has(const std::string& name) const
    {
        return m_handlers.count(name) > 0;
    }

    bool ActionRegistry::Run(const std::string& name, const std::string& uri) const
    {
        const auto found = m_handlers.find(name);
        if (found == m_handlers.end())
        {
            return false;
        }
        found->second(uri);
        return true;
    }

    std::vector<std::string> ActionRegistry::Names() const
    {
        std::vector<std::string> names;
        for (const auto& [name, handler] : m_handlers)
        {
            names.push_back(name);
        }
        return names;
    }
}
