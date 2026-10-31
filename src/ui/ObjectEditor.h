#pragma once

#include "AppContext.h"
#include "actions/ActionRegistry.h"
#include "kinds/ObjectKindUi.h"

#include <string>

namespace Gibson
{
    // Changing and removing the objects in the world.
    class ObjectEditor
    {
    public:
        ObjectEditor(AppContext& app, const ObjectKindUiRegistry& kindUis);

        // Asks the object's kind for the change, then keeps it.
        void EditObject(const std::string& uri);
        // Only the object goes; the file it points at stays where it is.
        void RemoveObject(const std::string& uri);

        // edit, remove.
        void Register(ActionRegistry& actions);

    private:
        AppContext& m_app;
        const ObjectKindUiRegistry& m_kindUis;
    };
}
