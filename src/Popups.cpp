#include "Popups.h"

namespace Gibson
{
    namespace
    {
        using NameCallback = std::function<void(std::optional<std::string>)>;

        struct NameDialog
        {
            GtkWidget* window;
            GtkWidget* entry;
            NameCallback done;
            bool answered{false};
        };

        void Finish(NameDialog* dialog, bool accepted)
        {
            if (dialog->answered)
            {
                return;
            }
            dialog->answered = true;
            std::optional<std::string> name;
            if (accepted)
            {
                g_autofree char* text = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(dialog->entry))));
                if (text[0] != '\0')
                {
                    name = text;
                }
            }
            dialog->done(name);
            gtk_window_destroy(GTK_WINDOW(dialog->window));
        }
    }

    void ShowContextMenu(GtkWidget* parent, double x, double y, const MenuContext& context)
    {
        g_autoptr(GMenu) menu = g_menu_new();
        g_autoptr(GMenu) first = g_menu_new();
        g_autoptr(GMenu) second = g_menu_new();
        g_autoptr(GMenu) third = g_menu_new();

        if (context.onItem)
        {
            g_menu_append(first, "_Open", "scene.open");
            if (context.isFolder)
            {
                g_menu_append(first, "Open in _Files", "scene.show-in-files");
            }
            g_menu_append(second, "Rena_me…", "scene.rename");
            g_menu_append(second, "Move to _Trash", "scene.trash");
            g_menu_append(third, "_Copy Path", "scene.copy-path");
            if (!context.isFolder)
            {
                g_menu_append(third, "Show in _Files", "scene.show-in-files");
            }
        }
        else
        {
            g_menu_append(first, "New _Folder…", "scene.new-folder");
            g_menu_append(second, "Open in _Files", "scene.show-in-files");
            g_menu_append(second, "_Copy Path", "scene.copy-path");
            if (context.canGoUp)
            {
                g_menu_append(third, "_Up", "scene.up");
            }
            g_menu_append(third, "_Refresh", "scene.refresh");
        }
        g_menu_append_section(menu, nullptr, G_MENU_MODEL(first));
        g_menu_append_section(menu, nullptr, G_MENU_MODEL(second));
        g_menu_append_section(menu, nullptr, G_MENU_MODEL(third));

        GtkWidget* popover = gtk_popover_menu_new_from_model(G_MENU_MODEL(menu));
        gtk_widget_set_parent(popover, parent);
        gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
        gtk_widget_set_halign(popover, GTK_ALIGN_START);
        const GdkRectangle rect{static_cast<int>(x), static_cast<int>(y), 1, 1};
        gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
        gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_BOTTOM);

        // The popover owns itself until closed; unparent once its action ran.
        g_signal_connect(popover, "closed", G_CALLBACK(+[](GtkPopover* popover, gpointer) {
            g_idle_add_once([](gpointer data) { gtk_widget_unparent(GTK_WIDGET(data)); }, popover);
        }), nullptr);
        gtk_popover_popup(GTK_POPOVER(popover));
    }

    void AskForName(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        const std::string& initial, bool selectStem, std::function<void(std::optional<std::string>)> done)
    {
        auto* dialog = new NameDialog{};
        dialog->done = std::move(done);

        dialog->window = gtk_window_new();
        GtkWindow* window = GTK_WINDOW(dialog->window);
        gtk_window_set_transient_for(window, parent);
        gtk_window_set_modal(window, TRUE);
        gtk_window_set_resizable(window, FALSE);
        gtk_window_set_title(window, title.c_str());
        g_object_set_data_full(G_OBJECT(window), "gibson-dialog", dialog, [](gpointer data) {
            auto* dialog = static_cast<NameDialog*>(data);
            if (!dialog->answered)
            {
                dialog->answered = true;
                dialog->done(std::nullopt);
            }
            delete dialog;
        });

        GtkWidget* header = gtk_header_bar_new();
        gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(header), FALSE);
        GtkWidget* cancel = gtk_button_new_with_mnemonic("_Cancel");
        GtkWidget* confirm = gtk_button_new_with_mnemonic(confirmLabel.c_str());
        gtk_widget_add_css_class(confirm, "suggested-action");
        gtk_header_bar_pack_start(GTK_HEADER_BAR(header), cancel);
        gtk_header_bar_pack_end(GTK_HEADER_BAR(header), confirm);
        gtk_window_set_titlebar(window, header);

        dialog->entry = gtk_entry_new();
        gtk_editable_set_text(GTK_EDITABLE(dialog->entry), initial.c_str());
        gtk_editable_set_width_chars(GTK_EDITABLE(dialog->entry), 32);
        gtk_entry_set_activates_default(GTK_ENTRY(dialog->entry), TRUE);
        gtk_widget_set_margin_start(dialog->entry, 18);
        gtk_widget_set_margin_end(dialog->entry, 18);
        gtk_widget_set_margin_top(dialog->entry, 18);
        gtk_widget_set_margin_bottom(dialog->entry, 18);
        gtk_window_set_child(window, dialog->entry);
        gtk_window_set_default_widget(window, confirm);

        g_signal_connect(cancel, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            Finish(static_cast<NameDialog*>(data), false);
        }), dialog);
        g_signal_connect(confirm, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            Finish(static_cast<NameDialog*>(data), true);
        }), dialog);
        g_signal_connect(dialog->entry, "activate", G_CALLBACK(+[](GtkEntry*, gpointer data) {
            Finish(static_cast<NameDialog*>(data), true);
        }), dialog);

        GtkEventController* keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType, gpointer data) -> gboolean {
            if (keyval == GDK_KEY_Escape)
            {
                Finish(static_cast<NameDialog*>(data), false);
                return TRUE;
            }
            return FALSE;
        }), dialog);
        gtk_widget_add_controller(dialog->window, keys);

        gtk_window_present(window);

        // Select the stem ("report" in "report.pdf"), or everything for folders.
        int end = -1;
        if (selectStem)
        {
            const auto dot = initial.rfind('.');
            if (dot != std::string::npos && dot > 0)
            {
                end = static_cast<int>(g_utf8_strlen(initial.c_str(), static_cast<gssize>(dot)));
            }
        }
        gtk_widget_grab_focus(dialog->entry);
        gtk_editable_select_region(GTK_EDITABLE(dialog->entry), 0, end);
    }

    void CopyToClipboard(GtkWidget* widget, const std::string& text)
    {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(widget), text.c_str());
    }
}
