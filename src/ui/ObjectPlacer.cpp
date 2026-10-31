#include "ObjectPlacer.h"

#include "Navigator.h"
#include "WorldEntries.h"

#include <iostream>
#include <memory>
#include <tuple>

namespace Gibson
{
    ObjectPlacer::ObjectPlacer(AppContext& app, const ObjectKindUiRegistry& kindUis)
        : m_app{app}
        , m_kindUis{kindUis}
    {
    }

    void ObjectPlacer::AddObjects(std::vector<WorldObject> objects, std::optional<Vec3> near)
    {
        auto [x, z] = near ? std::pair{near->x, near->z} : m_app.world.Frontier();
        std::string focus;
        for (WorldObject& object : objects)
        {
            // Pointing at something already in the world just selects it.
            if (const WorldObject* existing = !m_app.world.Kinds().Of(object).HasTarget() ? nullptr : m_app.world.FindTarget(object.target))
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

    void ObjectPlacer::AddFiles(bool folders)
    {
        struct Pending
        {
            ObjectPlacer* self;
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

    void ObjectPlacer::AddAsking(const std::string& kind)
    {
        const ObjectKindUi* ui = m_kindUis.Find(kind);
        if (ui == nullptr || !ui->CanAsk(AskMode::Add))
        {
            return;
        }
        const auto near = m_app.menuPoint;
        WorldObject seed;
        seed.kind = kind;
        ui->Ask(m_app.window->Gtk(), AskMode::Add, seed, {}, [this, near](WorldObject object) { AddObjects({std::move(object)}, near); });
    }

    void ObjectPlacer::PinToWorld(const std::string& uri)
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

    void ObjectPlacer::AddSpec(const std::string& spec)
    {
        if (std::optional<WorldObject> object = ParseWorldSpec(spec))
        {
            AddObjects({std::move(*object)}, std::nullopt);
        }
    }

    void ObjectPlacer::Register(ActionRegistry& actions)
    {
        actions.Add("add-file", [this](const std::string&) { AddFiles(false); });
        actions.Add("add-folder", [this](const std::string&) { AddFiles(true); });
        actions.Add("add-to-world", [this](const std::string& uri) { PinToWorld(uri); });
        for (const ObjectKindUi* ui : m_kindUis.All())
        {
            if (ui->CanAsk(AskMode::Add))
            {
                actions.Add("add-" + std::string{ui->Id()}, [this, kind = std::string{ui->Id()}](const std::string&) { AddAsking(kind); });
            }
        }
    }
}
