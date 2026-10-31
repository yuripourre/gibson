#include "WorldActions.h"

#include "ContextMenu.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "IsModelFile.h"
#include "Navigator.h"
#include "FormDialog.h"
#include "NameDialog.h"
#include "Uris.h"
#include "WorldEntries.h"

#include <functional>
#include <iostream>
#include <memory>
#include <tuple>

namespace Gibson
{
    namespace
    {
        std::string StemName(const std::string& uri)
        {
            g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
            g_autofree char* path = g_file_get_path(file);
            g_autofree char* base = path ? g_path_get_basename(path) : g_strdup(uri.c_str());
            std::string name = base;
            const size_t dot = name.rfind('.');
            if (dot != std::string::npos)
            {
                name.resize(dot);
            }
            return name.empty() ? std::string{"Icon"} : name;
        }

        void AskUrl(GtkWindow* window, const std::string& address, const std::string& name, std::function<void(std::optional<std::vector<std::string>>)> done)
        {
            AskForFields(window, "Add Web Link", "_Add",
                {{"_Address", address, "https://example.com", true}, {"_Name", name, "Optional; the site's name by default", false}}, std::move(done));
        }

        void AskCommand(GtkWindow* window, const std::string& title, const std::string& accept, const std::string& name, const std::string& command,
            const std::string& cwd, std::function<void(std::optional<std::vector<std::string>>)> done)
        {
            AskForFields(window, title, accept,
                {{"_Name", name, "yolo", true}, {"_Command", command, "What to run, as you would type it in a terminal", true},
                    {"_Folder", cwd, "Where to run it; your home folder by default", false}},
                std::move(done));
        }
    }

    WorldActions::WorldActions(AppContext& app)
        : m_app{app}
    {
    }

    const WorldObject* WorldActions::ObjectFor(const std::string& uri) const
    {
        const int index = m_app.scene.IndexOf(uri);
        if (index >= 0 && !m_app.scene.IsPadEntry(index))
        {
            return m_app.world.Find(m_app.scene.Entries()[static_cast<size_t>(index)].id);
        }
        return m_app.world.FindTarget(uri);
    }

    void WorldActions::AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near)
    {
        auto [x, z] = near ? std::pair{near->x, near->z} : m_app.world.Frontier();
        std::string focus;
        for (WorldObject& object : objects)
        {
            // Pointing at something already in the world just selects it.
            if (const WorldObject* existing =
                    object.type == ObjectType::Command || object.type == ObjectType::Unassigned ? nullptr : m_app.world.FindTarget(object.target))
            {
                focus = existing->target;
                continue;
            }
            std::tie(object.x, object.z) = m_app.world.FreeSpot(SnapToGrid(x), SnapToGrid(z));
            const std::string target = object.target;
            const std::string id = m_app.world.Add(std::move(object));
            focus = target.empty() ? CommandUri(id) : target;
        }
        if (m_app.navigator->InWorld() || m_app.scene.HasBrowsePad())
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
        AskUrl(m_app.window->Gtk(), "", "", [this, near](std::optional<std::vector<std::string>> values) {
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
        AskCommand(m_app.window->Gtk(), "Add Command", "_Add", "", "", "", [this, near](std::optional<std::vector<std::string>> values) {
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
            case ObjectType::Unassigned:
                AskForName(m_app.window->Gtk(), "Rename Label", "_Rename", shown, false, [object, save](std::optional<std::string> name) {
                    if (name)
                    {
                        WorldObject edited = object;
                        edited.name = *name;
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
        m_app.navigator->Show(Navigator::Mode::Refresh);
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

    void WorldActions::FinishAssign(WorldObject icon, WorldObject updated, const std::string& selectUri)
    {
        if (updated.type != ObjectType::Command && updated.type != ObjectType::Unassigned)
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
        m_app.navigator->Show(Navigator::Mode::Refresh, selectUri.empty() ? ObjectUri(updated) : selectUri);
    }

    void WorldActions::ApplyImportedModel(const ImportResult& result, std::optional<Vec3> near, int targetIndex, const std::string& defaultName)
    {
        if (!result.error.empty())
        {
            if (near)
            {
                const WindowPoint at = m_app.frames->ScreenPoint(*near + Vec3{0, 0.25f, 0});
                m_app.window->ShowCard("Model", result.error, at.x, at.y);
            }
            return;
        }
        if (targetIndex >= 0 && targetIndex < static_cast<int>(m_app.scene.Entries().size()))
        {
            const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(targetIndex)];
            if (m_app.formats.RoleOf(entry) == Role::Gateway)
            {
                targetIndex = -1;
            }
        }
        if (targetIndex >= 0)
        {
            const WorldObject* found = ObjectFor(m_app.scene.Entries()[static_cast<size_t>(targetIndex)].uri);
            if (found)
            {
                WorldObject updated = *found;
                updated.model = result.key;
                m_app.world.Update(updated);
                m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(updated));
                return;
            }
        }
        WorldObject object;
        object.type = ObjectType::Unassigned;
        object.model = result.key;
        object.name = defaultName;
        auto [x, z] = near ? std::pair{near->x, near->z} : m_app.world.Frontier();
        std::tie(object.x, object.z) = m_app.world.FreeSpot(SnapToGrid(x), SnapToGrid(z));
        const std::string id = m_app.world.Add(std::move(object));
        m_app.navigator->Show(Navigator::Mode::Refresh, UnassignedUri(id));
    }

    void WorldActions::DropModels(std::vector<std::string> uris, std::optional<Vec3> near, int targetIndex)
    {
        if ((!m_app.navigator->InWorld() && !m_app.scene.HasBrowsePad()) || uris.empty())
        {
            return;
        }
        struct Pending
        {
            WorldActions* self;
            std::vector<std::string> uris;
            std::optional<Vec3> near;
            int targetIndex;
            size_t next{};
            float x{};
            float z{};
        };
        auto* pending = new Pending{this, std::move(uris), near, targetIndex, 0, 0, 0};
        if (pending->near)
        {
            pending->x = pending->near->x;
            pending->z = pending->near->z;
        }
        else
        {
            std::tie(pending->x, pending->z) = m_app.world.Frontier();
        }
        auto step = std::make_shared<std::function<void()>>();
        *step = [pending, step]() {
            if (pending->next >= pending->uris.size())
            {
                delete pending;
                return;
            }
            const std::string uri = pending->uris[pending->next++];
            const int target = pending->next == 1 ? pending->targetIndex : -1;
            const std::optional<Vec3> spot = Vec3{pending->x, 0, pending->z};
            pending->self->m_app.models.Import(uri, [pending, step, uri, target, spot](ImportResult result) {
                pending->self->ApplyImportedModel(result, spot, target, StemName(uri));
                if (pending->next < pending->uris.size())
                {
                    std::tie(pending->x, pending->z) =
                        pending->self->m_app.world.FreeSpot(SnapToGrid(pending->x), SnapToGrid(pending->z + 2.3f));
                }
                (*step)();
            });
        };
        (*step)();
    }

    void WorldActions::AssignFile(const std::string& uri, bool folders)
    {
        const WorldObject* icon = ObjectFor(uri);
        if (icon == nullptr)
        {
            return;
        }
        struct Pending
        {
            WorldActions* self;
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
            updated.type = ObjectType::Path;
            updated.target = target;
            updated.command.clear();
            updated.cwd.clear();
            pending->self->FinishAssign(pending->icon, updated, target);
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

    void WorldActions::AssignUrl(const std::string& uri)
    {
        const WorldObject* icon = ObjectFor(uri);
        if (icon == nullptr)
        {
            return;
        }
        const WorldObject object = *icon;
        AskUrl(m_app.window->Gtk(), "", object.name, [this, object](std::optional<std::vector<std::string>> values) {
            if (!values)
            {
                return;
            }
            WorldObject updated = object;
            updated.type = ObjectType::Url;
            updated.target = NormalizeUrl((*values)[0]);
            updated.name = (*values)[1];
            updated.command.clear();
            updated.cwd.clear();
            FinishAssign(object, updated, updated.target);
        });
    }

    void WorldActions::AssignCommand(const std::string& uri)
    {
        const WorldObject* icon = ObjectFor(uri);
        if (icon == nullptr)
        {
            return;
        }
        const WorldObject object = *icon;
        AskCommand(m_app.window->Gtk(), "Assign Command", "_Assign", object.name, object.command, object.cwd,
            [this, object](std::optional<std::vector<std::string>> values) {
                if (!values)
                {
                    return;
                }
                WorldObject updated = object;
                updated.type = ObjectType::Command;
                updated.name = (*values)[0];
                updated.command = (*values)[1];
                updated.cwd = (*values)[2];
                updated.target.clear();
                FinishAssign(object, updated, CommandUri(updated.id));
            });
    }

    void WorldActions::ChangeLook(const std::string& uri)
    {
        const WorldObject* object = ObjectFor(uri);
        if (object == nullptr || m_app.formats.RoleOf(m_app.scene.Entries()[static_cast<size_t>(m_app.scene.IndexOf(uri))]) == Role::Gateway)
        {
            return;
        }
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, "Change Look");
        gtk_file_dialog_set_accept_label(dialog, "_Use");
        auto* pending = new std::pair<WorldActions*, WorldObject>{this, *object};
        auto done = [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<std::pair<WorldActions*, WorldObject>> pending{static_cast<std::pair<WorldActions*, WorldObject>*>(data)};
            GtkFileDialog* dialog = GTK_FILE_DIALOG(source);
            g_autoptr(GFile) file = gtk_file_dialog_open_finish(dialog, result, nullptr);
            if (file == nullptr)
            {
                return;
            }
            g_autofree char* modelUri = g_file_get_uri(file);
            pending->first->m_app.models.Import(modelUri, [self = pending->first, object = pending->second](ImportResult imported) {
                if (!imported.error.empty())
                {
                    std::cerr << "model import failed: " << imported.error << std::endl;
                    return;
                }
                WorldObject updated = object;
                updated.model = imported.key;
                self->m_app.world.Update(updated);
                self->m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(updated));
            });
        };
        gtk_file_dialog_open(dialog, m_app.window->Gtk(), nullptr, done, pending);
        g_object_unref(dialog);
    }

    void WorldActions::DefaultLook(const std::string& uri)
    {
        if (const WorldObject* object = ObjectFor(uri))
        {
            WorldObject updated = *object;
            updated.model.clear();
            m_app.world.Update(updated);
            m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(updated));
        }
    }
}
