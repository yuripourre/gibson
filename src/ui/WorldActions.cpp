#include "WorldActions.h"

#include "FrameLoop.h"
#include "Highlights.h"
#include "Navigator.h"
#include "FormDialog.h"
#include "NameDialog.h"
#include "Uris.h"
#include "WorldEntries.h"

#include <iostream>
#include <memory>
#include <tuple>

namespace Gibson
{
    WorldActions::WorldActions(AppContext& app)
        : m_app{app}
    {
    }

    const WorldObject* WorldActions::ObjectFor(const std::string& uri) const
    {
        const int index = m_app.navigator->InWorld() ? m_app.scene.IndexOf(uri) : -1;
        return index >= 0 ? m_app.world.Find(m_app.scene.Entries()[index].id) : nullptr;
    }

    void WorldActions::AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near)
    {
        auto [x, z] = near ? std::pair{near->x, near->z} : m_app.world.Frontier();
        std::string focus;
        for (WorldObject& object : objects)
        {
            // Pointing at something already in the world just selects it.
            if (const WorldObject* existing = object.type == ObjectType::Command ? nullptr : m_app.world.FindTarget(object.target))
            {
                focus = existing->target;
                continue;
            }
            std::tie(object.x, object.z) = m_app.world.FreeSpot(SnapToGrid(x), SnapToGrid(z));
            const std::string target = object.target;
            const std::string id = m_app.world.Add(std::move(object));
            focus = target.empty() ? CommandUri(id) : target;
        }
        if (m_app.navigator->InWorld())
        {
            m_app.navigator->Show(Navigator::Mode::Refresh, focus);
        }
    }

    void WorldActions::AddFiles(bool folders)
    {
        struct Pending
        {
            WorldActions* self;
            std::optional<Vec3> near;
            bool folders;
        };
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, folders ? "Add Folders to the World" : "Add Files to the World");
        gtk_file_dialog_set_accept_label(dialog, "_Add");
        auto done = [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<Pending> pending{static_cast<Pending*>(data)};
            GtkFileDialog* dialog = GTK_FILE_DIALOG(source);
            g_autoptr(GListModel) files = pending->folders ? gtk_file_dialog_select_multiple_folders_finish(dialog, result, nullptr)
                                                           : gtk_file_dialog_open_multiple_finish(dialog, result, nullptr);
            if (files == nullptr)
            {
                return;
            }
            std::vector<WorldObject> objects;
            for (guint i = 0; i < g_list_model_get_n_items(files); ++i)
            {
                g_autoptr(GFile) file = G_FILE(g_list_model_get_item(files, i));
                g_autofree char* uri = g_file_get_uri(file);
                WorldObject object;
                object.target = uri;
                objects.push_back(std::move(object));
            }
            pending->self->AddObjects(std::move(objects), pending->near);
        };
        auto* pending = new Pending{this, m_app.menuPoint, folders};
        if (folders)
        {
            gtk_file_dialog_select_multiple_folders(dialog, m_app.window->Gtk(), nullptr, done, pending);
        }
        else
        {
            gtk_file_dialog_open_multiple(dialog, m_app.window->Gtk(), nullptr, done, pending);
        }
        g_object_unref(dialog);
    }

    void WorldActions::AddUrl()
    {
        const auto near = m_app.menuPoint;
        AskForFields(m_app.window->Gtk(), "Add Web Link", "_Add",
            {{"_Address", "", "https://example.com", true}, {"_Name", "", "Optional; the site's name by default", false}},
            [this, near](std::optional<std::vector<std::string>> values) {
                if (!values)
                {
                    return;
                }
                WorldObject object;
                object.type = ObjectType::Url;
                object.target = NormalizeUrl((*values)[0]);
                object.name = (*values)[1];
                AddObjects({std::move(object)}, near);
            });
    }

    void WorldActions::AddCommand()
    {
        const auto near = m_app.menuPoint;
        AskForFields(m_app.window->Gtk(), "Add Command", "_Add",
            {{"_Name", "", "yolo", true}, {"_Command", "", "What to run, as you would type it in a terminal", true},
                {"_Folder", "", "Where to run it; your home folder by default", false}},
            [this, near](std::optional<std::vector<std::string>> values) {
                if (!values)
                {
                    return;
                }
                WorldObject object;
                object.type = ObjectType::Command;
                object.name = (*values)[0];
                object.command = (*values)[1];
                object.cwd = (*values)[2];
                AddObjects({std::move(object)}, near);
            });
    }

    void WorldActions::EditObject(const std::string& uri)
    {
        const WorldObject* found = ObjectFor(uri);
        if (found == nullptr)
        {
            return;
        }
        const WorldObject object = *found;
        const int index = m_app.scene.IndexOf(uri);
        const std::string shown = index >= 0 ? m_app.scene.Entries()[index].name : object.name;
        auto save = [this](const WorldObject& edited) {
            m_app.world.Update(edited);
            m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(edited));
        };
        switch (object.type)
        {
            case ObjectType::Path:
                AskForName(m_app.window->Gtk(), "Rename Label", "_Rename", shown, false, [object, save](std::optional<std::string> name) {
                    if (name)
                    {
                        WorldObject edited = object;
                        edited.name = *name;
                        save(edited);
                    }
                });
                break;
            case ObjectType::Url:
                AskForFields(m_app.window->Gtk(), "Edit Web Link", "_Save",
                    {{"_Address", object.target, "https://example.com", true}, {"_Name", object.name, "Optional; the site's name by default", false}},
                    [object, save](std::optional<std::vector<std::string>> values) {
                        if (values)
                        {
                            WorldObject edited = object;
                            edited.target = NormalizeUrl((*values)[0]);
                            edited.name = (*values)[1];
                            save(edited);
                        }
                    });
                break;
            case ObjectType::Command:
                AskForFields(m_app.window->Gtk(), "Edit Command", "_Save",
                    {{"_Name", object.name, "yolo", true}, {"_Command", object.command, "What to run, as you would type it in a terminal", true},
                        {"_Folder", object.cwd, "Where to run it; your home folder by default", false}},
                    [object, save](std::optional<std::vector<std::string>> values) {
                        if (values)
                        {
                            WorldObject edited = object;
                            edited.name = (*values)[0];
                            edited.command = (*values)[1];
                            edited.cwd = (*values)[2];
                            save(edited);
                        }
                    });
                break;
        }
    }

    void WorldActions::RemoveObject(const std::string& uri)
    {
        // Only the object goes; the file it points at stays where it is.
        if (const WorldObject* object = ObjectFor(uri))
        {
            m_app.world.Remove(object->id);
            m_app.navigator->Show(Navigator::Mode::Refresh);
        }
    }

    void WorldActions::PinToWorld(const std::string& uri)
    {
        if (m_app.navigator->InWorld() || uri.empty() || m_app.navigator->IsDoor(uri))
        {
            return;
        }
        if (m_app.world.FindTarget(uri))
        {
            std::cout << uri << " is already in the world" << std::endl;
            return;
        }
        WorldObject object;
        object.target = uri;
        std::tie(object.x, object.z) = m_app.world.Frontier();
        m_app.world.Add(std::move(object));
        std::cout << "added " << uri << " to the world" << std::endl;
    }

    void WorldActions::RunCommand(const std::string& id)
    {
        const WorldObject* object = m_app.world.Find(id);
        if (object == nullptr || object->type != ObjectType::Command)
        {
            return;
        }
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        const std::string error = m_app.commands.Run(id, object->name, object->command, ExpandHome(object->cwd), G_APP_LAUNCH_CONTEXT(context));
        if (error.empty())
        {
            return;
        }
        std::cerr << "cannot run " << object->name << ": " << error << std::endl;
        const int index = m_app.scene.IndexOf(CommandUri(id));
        if (index >= 0)
        {
            m_app.highlights->CancelCard();
            const WindowPoint at = m_app.frames->ScreenPoint(m_app.scene.Anchor(index) + Vec3{0, 0.25f, 0});
            m_app.window->ShowCard(object->name, error == "already running" ? "Already running in a terminal" : "Cannot run: " + error, at.x, at.y);
        }
    }

    void WorldActions::AddToWorld(const std::string& spec)
    {
        if (std::optional<WorldObject> object = ParseWorldSpec(spec))
        {
            AddObjects({std::move(*object)}, std::nullopt);
        }
    }
}
