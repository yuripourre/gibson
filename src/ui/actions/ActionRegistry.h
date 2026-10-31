#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    // What an action does. `uri` is what the context menu was opened on (the
    // current folder when it was opened on the floor).
    using ActionHandler = std::function<void(const std::string& uri)>;

    // The named things a menu item or a key can do ("open", "go-to", ...).
    // Each feature registers its own in a Register(ActionRegistry&), and App
    // turns the lot into "scene.*" actions: a new action is one Add call and
    // one menu item, with no switch to extend.
    class ActionRegistry
    {
    public:
        // Adds an action; a name already taken is refused (returns false).
        bool Add(std::string name, ActionHandler handler);
        bool Has(const std::string& name) const;
        // Runs the action called `name` on `uri`; false when there is none.
        bool Run(const std::string& name, const std::string& uri) const;
        std::vector<std::string> Names() const;
        const std::map<std::string, ActionHandler>& All() const { return m_handlers; }

    private:
        std::map<std::string, ActionHandler> m_handlers;
    };
}
