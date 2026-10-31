#pragma once

#include "AppContext.h"
#include "CommandActions.h"
#include "LookActions.h"
#include "ObjectAssigner.h"
#include "ObjectEditor.h"
#include "ObjectPlacer.h"
#include "actions/ActionRegistry.h"
#include "kinds/ObjectKindUi.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Building the world. It holds the parts that each do one thing and
    // forwards to them, so the rest of the app has one place to ask:
    //
    //   ObjectPlacer    new objects on free spots
    //   ObjectEditor    changing and removing objects
    //   ObjectAssigner  turning unassigned icons into something
    //   LookActions     3D looks and dropped models
    //   CommandActions  running command objects
    //
    // The dialogs for each kind of object come from the ObjectKindUi registry.
    class WorldActions
    {
    public:
        explicit WorldActions(AppContext& app);

        // The world object shown as `uri`, when in the world.
        const WorldObject* ObjectFor(const std::string& uri) const;
        void AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near) { m_placer.AddObjects(std::move(objects), near); }
        void EditObject(const std::string& uri) { m_editor.EditObject(uri); }
        void RemoveObject(const std::string& uri) { m_editor.RemoveObject(uri); }
        void PinToWorld(const std::string& uri) { m_placer.PinToWorld(uri); }
        void RunCommand(const std::string& id) { m_commands.RunCommand(id); }
        // "url|name|address", "command|name|command line|folder" or "path|uri".
        void AddToWorld(const std::string& spec) { m_placer.AddSpec(spec); }
        void DropModels(std::vector<std::string> uris, std::optional<Vec3> near, int targetIndex)
        {
            m_looks.DropModels(std::move(uris), near, targetIndex);
        }

        // Every world action: the parts' own, and add-/assign- for each kind with a UI.
        void Register(ActionRegistry& actions);

        const ObjectKindUiRegistry& KindUis() const { return m_kindUis; }

    private:
        AppContext& m_app;
        ObjectKindUiRegistry m_kindUis;
        ObjectPlacer m_placer;
        ObjectEditor m_editor;
        ObjectAssigner m_assigner;
        LookActions m_looks;
        CommandActions m_commands;
    };
}
