#include "WorldActions.h"

#include "ObjectLookup.h"

namespace Gibson
{
    WorldActions::WorldActions(AppContext& app)
        : m_app{app}
        , m_kindUis{MakeBuiltinKindUis()}
        , m_placer{app, m_kindUis}
        , m_editor{app, m_kindUis}
        , m_assigner{app, m_kindUis}
        , m_looks{app}
        , m_commands{app}
    {
    }

    const WorldObject* WorldActions::ObjectFor(const std::string& uri) const
    {
        return ObjectForUri(m_app, uri);
    }

    void WorldActions::Register(ActionRegistry& actions)
    {
        m_placer.Register(actions);
        m_editor.Register(actions);
        m_assigner.Register(actions);
        m_looks.Register(actions);
    }
}
