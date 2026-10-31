#include "ObjectAssigner.h"

#include "Navigator.h"
#include "ObjectLookup.h"
#include "WorldEntries.h"

#include <memory>

namespace Gibson
{
    ObjectAssigner::ObjectAssigner(AppContext& app, const ObjectKindUiRegistry& kindUis)
        : m_app{app}
        , m_kindUis{kindUis}
    {
    }

    void ObjectAssigner::Finish(const WorldObject& icon, WorldObject updated)
    {
        if (m_app.world.Kinds().Of(updated).HasTarget())
        {
            if (const WorldObject* existing = m_app.world.FindTarget(updated.target))
            {
                WorldObject merged = *existing;
                merged.model = icon.model.empty() ? merged.model : icon.model;
                merged.x = icon.x;
                merged.z = icon.z;
                m_app.world.Update(merged);
                m_app.world.Remove(icon.id);
                m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(merged));
                return;
            }
        }
        updated.model = icon.model;
        updated.x = icon.x;
        updated.z = icon.z;
        m_app.world.Update(updated);
        m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(updated));
    }

    void ObjectAssigner::AssignFile(const std::string& uri, bool folders)
    {
        const WorldObject* icon = ObjectForUri(m_app, uri);
        if (icon == nullptr)
        {
            return;
        }
        struct Pending
        {
            ObjectAssigner* self;
            WorldObject icon;
            bool folders;
        };
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, folders ? "Assign Folder" : "Assign File");
        gtk_file_dialog_set_accept_label(dialog, "_Assign");
        auto done = [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<Pending> pending{static_cast<Pending*>(data)};
            GtkFileDialog* dialog = GTK_FILE_DIALOG(source);
            g_autoptr(GFile) file = pending->folders ? gtk_file_dialog_select_folder_finish(dialog, result, nullptr)
                                                     : gtk_file_dialog_open_finish(dialog, result, nullptr);
            if (file == nullptr)
            {
                return;
            }
            g_autofree char* target = g_file_get_uri(file);
            WorldObject updated = pending->icon;
            updated.kind = ObjectKinds::Path;
            updated.target = target;
            updated.name.clear();
            updated.command.clear();
            updated.cwd.clear();
            updated.shared = false;
            pending->self->Finish(pending->icon, updated);
        };
        auto* pending = new Pending{this, *icon, folders};
        if (folders)
        {
            gtk_file_dialog_select_folder(dialog, m_app.window->Gtk(), nullptr, done, pending);
        }
        else
        {
            gtk_file_dialog_open(dialog, m_app.window->Gtk(), nullptr, done, pending);
        }
        g_object_unref(dialog);
    }

    void ObjectAssigner::AssignAsking(const std::string& uri, const std::string& kind)
    {
        const WorldObject* found = ObjectForUri(m_app, uri);
        const ObjectKindUi* ui = m_kindUis.Find(kind);
        if (found == nullptr || ui == nullptr || !ui->CanAsk(AskMode::Assign))
        {
            return;
        }
        const WorldObject icon = *found;
        // The dialog starts from the icon's name only.
        WorldObject seed = icon;
        if (icon.kind == ObjectKinds::Unassigned)
        {
            seed.target.clear();
            seed.command.clear();
            seed.cwd.clear();
            seed.shared = false;
        }
        ui->Ask(m_app.window->Gtk(), AskMode::Assign, seed, icon.name, [this, icon](WorldObject updated) { Finish(icon, std::move(updated)); });
    }

    void ObjectAssigner::Register(ActionRegistry& actions)
    {
        actions.Add("assign-file", [this](const std::string& uri) { AssignFile(uri, false); });
        actions.Add("assign-folder", [this](const std::string& uri) { AssignFile(uri, true); });
        for (const ObjectKindUi* ui : m_kindUis.All())
        {
            if (ui->CanAsk(AskMode::Assign))
            {
                actions.Add("assign-" + std::string{ui->Id()},
                    [this, kind = std::string{ui->Id()}](const std::string& uri) { AssignAsking(uri, kind); });
            }
        }
    }
}
