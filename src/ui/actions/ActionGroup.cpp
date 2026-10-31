#include "ActionGroup.h"

namespace Gibson
{
    namespace
    {
        struct Binding
        {
            const ActionRegistry* registry;
            std::string name;
            std::function<std::string()> menuUri;
        };

        void OnActivate(GSimpleAction*, GVariant*, gpointer data)
        {
            const auto* binding = static_cast<Binding*>(data);
            binding->registry->Run(binding->name, binding->menuUri());
        }

        void FreeBinding(gpointer data, GClosure*)
        {
            delete static_cast<Binding*>(data);
        }
    }

    void InstallActions(GtkWidget* widget, const ActionRegistry& registry, std::function<std::string()> menuUri)
    {
        GSimpleActionGroup* group = g_simple_action_group_new();
        for (const std::string& name : registry.Names())
        {
            GSimpleAction* action = g_simple_action_new(name.c_str(), nullptr);
            g_signal_connect_data(action, "activate", G_CALLBACK(OnActivate), new Binding{&registry, name, menuUri}, &FreeBinding,
                static_cast<GConnectFlags>(0));
            g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(action));
            g_object_unref(action);
        }
        gtk_widget_insert_action_group(widget, SceneActionGroup, G_ACTION_GROUP(group));
        g_object_unref(group);
    }
}
