#include "LookActions.h"

#include "FrameLoop.h"
#include "Navigator.h"
#include "ObjectLookup.h"
#include "WorldEntries.h"

#include <functional>
#include <iostream>
#include <memory>
#include <tuple>

namespace Gibson
{
    namespace
    {
        // How far the next dropped model goes along the row.
        constexpr float DropStepZ = 2.3f;
        constexpr float LabelLift = 0.25f;
        const char* const DefaultIconName = "Icon";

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
            return name.empty() ? std::string{DefaultIconName} : name;
        }
    }

    LookActions::LookActions(AppContext& app)
        : m_app{app}
    {
    }

    void LookActions::ApplyImportedModel(const ImportResult& result, std::optional<Vec3> near, int targetIndex, const std::string& defaultName)
    {
        if (!result.error.empty())
        {
            if (near)
            {
                const WindowPoint at = m_app.frames->ScreenPoint(*near + Vec3{0, LabelLift, 0});
                m_app.window->ShowCard("Model", result.error, at.x, at.y);
            }
            return;
        }
        if (targetIndex >= 0 && targetIndex < static_cast<int>(m_app.scene.Entries().size()))
        {
            const Entry& entry = m_app.scene.Entries()[static_cast<size_t>(targetIndex)];
            if (!m_app.formats.Draggable(entry))
            {
                targetIndex = -1;
            }
        }
        if (targetIndex >= 0)
        {
            const WorldObject* found = ObjectForUri(m_app, m_app.scene.Entries()[static_cast<size_t>(targetIndex)].uri);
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
        object.kind = ObjectKinds::Unassigned;
        object.model = result.key;
        object.name = defaultName;
        auto [x, z] = near ? std::pair{near->x, near->z} : m_app.world.Frontier();
        std::tie(object.x, object.z) = m_app.world.FreeSpot(SnapToGrid(x), SnapToGrid(z));
        const std::string id = m_app.world.Add(std::move(object));
        m_app.navigator->Show(Navigator::Mode::Refresh, UnassignedUri(id));
    }

    void LookActions::DropModels(std::vector<std::string> uris, std::optional<Vec3> near, int targetIndex)
    {
        if ((!m_app.navigator->InWorld() && !m_app.scene.HasBrowsePad()) || uris.empty())
        {
            return;
        }
        struct Pending
        {
            LookActions* self;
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
                        pending->self->m_app.world.FreeSpot(SnapToGrid(pending->x), SnapToGrid(pending->z + DropStepZ));
                }
                (*step)();
            });
        };
        (*step)();
    }

    void LookActions::ChangeLook(const std::string& uri)
    {
        const WorldObject* object = ObjectForUri(m_app, uri);
        if (object == nullptr || !m_app.formats.Draggable(m_app.scene.Entries()[static_cast<size_t>(m_app.scene.IndexOf(uri))]))
        {
            return;
        }
        using Pending = std::pair<LookActions*, WorldObject>;
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, "Change Look");
        gtk_file_dialog_set_accept_label(dialog, "_Use");
        auto* pending = new Pending{this, *object};
        auto done = [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<Pending> pending{static_cast<Pending*>(data)};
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

    void LookActions::DefaultLook(const std::string& uri)
    {
        if (const WorldObject* object = ObjectForUri(m_app, uri))
        {
            WorldObject updated = *object;
            updated.model.clear();
            m_app.world.Update(updated);
            m_app.navigator->Show(Navigator::Mode::Refresh, ObjectUri(updated));
        }
    }

    void LookActions::Register(ActionRegistry& actions)
    {
        actions.Add("change-look", [this](const std::string& uri) { ChangeLook(uri); });
        actions.Add("default-look", [this](const std::string& uri) { DefaultLook(uri); });
    }
}
