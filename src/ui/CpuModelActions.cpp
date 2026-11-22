#include "CpuModelActions.h"

#include "FrameLoop.h"

#include <gio/gio.h>
#include <gtk/gtk.h>

#include <iostream>
#include <memory>

namespace Gibson
{
    void PickPrismModel(AppContext& app, const std::string& title, std::function<void(const std::string& key)> done)
    {
        using Pending = std::pair<AppContext*, std::function<void(const std::string&)>>;
        GtkFileDialog* dialog = gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog, title.c_str());
        gtk_file_dialog_set_accept_label(dialog, "_Use");
        auto* pending = new Pending{&app, std::move(done)};
        auto chosen = [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<Pending> pending{static_cast<Pending*>(data)};
            g_autoptr(GFile) file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, nullptr);
            if (file == nullptr)
            {
                return;
            }
            g_autofree char* uri = g_file_get_uri(file);
            pending->first->models.Import(uri, [done = std::move(pending->second)](ImportResult imported) {
                if (!imported.error.empty())
                {
                    std::cerr << "prism model import failed: " << imported.error << std::endl;
                    return;
                }
                done(imported.key);
            });
        };
        gtk_file_dialog_open(dialog, app.window ? app.window->Gtk() : nullptr, nullptr, chosen, pending);
        g_object_unref(dialog);
    }

    CpuModelActions::CpuModelActions(AppContext& app)
        : m_app{app}
    {
    }

    void CpuModelActions::Start()
    {
        const std::string chosen = m_app.config.cpuModel;
        if (chosen.empty())
        {
            return;
        }
        if (ModelStore::IsKey(chosen))
        {
            if (!Show(chosen, false))
            {
                std::cerr << "cpu-model " << chosen << " is not in " << m_app.models.Directory() << std::endl;
            }
            return;
        }
        g_autoptr(GFile) file = g_file_new_for_path(chosen.c_str());
        g_autofree char* uri = g_file_get_uri(file);
        m_app.models.Import(uri, [this, chosen](ImportResult imported) {
            if (!imported.error.empty())
            {
                std::cerr << "cpu-model " << chosen << ": " << imported.error << std::endl;
                return;
            }
            // Unless it was changed meanwhile.
            if (m_app.config.cpuModel == chosen)
            {
                Show(imported.key, false);
            }
        });
    }

    bool CpuModelActions::Apply(const std::string& key)
    {
        return Show(key, true);
    }

    bool CpuModelActions::Show(const std::string& key, bool save)
    {
        std::shared_ptr<const ModelMesh> mesh;
        if (!key.empty())
        {
            mesh = m_app.models.Get(key);
            if (!mesh)
            {
                return false;
            }
        }
        if (save)
        {
            m_app.config.cpuModel = key;
            if (!Config::SaveCpuModel(key))
            {
                std::cerr << "cannot save cpu-model to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
        }
        m_app.landscape.SetCpuModel(std::move(mesh));
        if (m_app.frames)
        {
            m_app.frames->Ambient();
            m_app.frames->Invalidate();
        }
        if (key != m_key)
        {
            m_key = key;
            if (m_changed)
            {
                m_changed(m_key);
            }
        }
        return true;
    }

    void CpuModelActions::Register(ActionRegistry& actions)
    {
        actions.Add("cpu-model-set", [this](const std::string&) {
            PickPrismModel(m_app, "Model for the CPU Prism", [this](const std::string& key) { Apply(key); });
        });
        actions.Add("cpu-model-clear", [this](const std::string&) { Apply({}); });
    }
}
