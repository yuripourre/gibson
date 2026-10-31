#include "ObjectEditor.h"

#include "Navigator.h"
#include "ObjectLookup.h"
#include "WorldEntries.h"

namespace Gibson
{
    ObjectEditor::ObjectEditor(AppContext& app, const ObjectKindUiRegistry& kindUis)
        : m_app{app}
        , m_kindUis{kindUis}
    {
    }

    void ObjectEditor::EditObject(const std::string& uri)
    {
        const WorldObject* found = ObjectForUri(m_app, uri);
        if (found == nullptr)
        {
            return;
        }
        const ObjectKindUi* ui = m_kindUis.Find(m_app.world.Kinds().Resolve(found->kind));
        if (ui == nullptr || !ui->CanAsk(AskMode::Edit))
        {
            return;
        }
        const WorldObject object = *found;
        const int index = m_app.scene.IndexOf(uri);
        const std::string shown = index >= 0 ? m_app.scene.Entries()[index].name : object.name;
        ui->Ask(m_app.window->Gtk(), AskMode::Edit, object, shown, [this](WorldObject edited) {
            m_app.world.Update(edited);
            m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(edited));
        });
    }

    void ObjectEditor::RemoveObject(const std::string& uri)
    {
        if (const WorldObject* object = ObjectForUri(m_app, uri))
        {
            m_app.world.Remove(object->id);
            m_app.navigator->Show(Navigator::Mode::Refresh);
        }
    }

    void ObjectEditor::Register(ActionRegistry& actions)
    {
        actions.Add("edit", [this](const std::string& uri) { EditObject(uri); });
        actions.Add("remove", [this](const std::string& uri) { RemoveObject(uri); });
    }
}
