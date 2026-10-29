#include "Popups.h"

#include "Navigation.h"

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
            // Location dialogs only: where relative paths start.
            std::string cwd;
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

        if (context.isDoor)
        {
            g_menu_append(first, "_Open", "scene.open");
        }
        else if (context.inWorld && context.onItem)
        {
            g_menu_append(first, context.isCommand ? "_Run" : "_Open", "scene.open");
            if (context.isFolder)
            {
                g_menu_append(first, "Open in _Files", "scene.show-in-files");
            }
            g_menu_append(second, context.isUrl || context.isCommand ? "_Edit…" : "Rena_me Label…", "scene.edit");
            g_menu_append(second, "_Remove from World", "scene.remove");
            g_menu_append(third, context.isUrl ? "_Copy Address" : context.isCommand ? "_Copy Command" : "_Copy Path", "scene.copy-path");
            if (!context.isFolder && !context.isUrl && !context.isCommand)
            {
                g_menu_append(third, "Show in _Files", "scene.show-in-files");
            }
        }
        else if (context.inWorld)
        {
            g_menu_append(first, "Add _File…", "scene.add-file");
            g_menu_append(first, "Add F_older…", "scene.add-folder");
            g_menu_append(first, "Add _Web Link…", "scene.add-url");
            g_menu_append(first, "Add _Command…", "scene.add-command");
            g_menu_append(second, "_Go to Folder…", "scene.go-to");
            g_menu_append(second, context.walking ? "Stop _Walking" : "_Walk Around", "scene.walk");
            g_menu_append(third, "_Refresh", "scene.refresh");
        }
        else if (context.onItem)
        {
            g_menu_append(first, "_Open", "scene.open");
            if (context.isFolder)
            {
                g_menu_append(first, "Open in _Files", "scene.show-in-files");
            }
            g_menu_append(first, "Add to _World", "scene.add-to-world");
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
            g_menu_append(first, "Add This Folder to _World", "scene.add-to-world");
            g_menu_append(second, "_Go to Folder…", "scene.go-to");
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

    namespace
    {
        // A one-entry dialog, presented with the entry focused.
        NameDialog* OpenNameDialog(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
            const std::string& initial, NameCallback done)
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
            gtk_widget_grab_focus(dialog->entry);
            return dialog;
        }

        // Completes the folder name being typed, or rings the bell when there
        // is nothing to add.
        void CompleteFolder(NameDialog* dialog)
        {
            GtkEditable* editable = GTK_EDITABLE(dialog->entry);
            const std::string text = gtk_editable_get_text(editable);
            const std::optional<std::string> completed = CompleteFolderPath(text, dialog->cwd);
            if (!completed || *completed == text)
            {
                gtk_widget_error_bell(dialog->entry);
            }
            if (completed)
            {
                gtk_editable_set_text(editable, completed->c_str());
                gtk_editable_set_position(editable, -1);
            }
        }
    }

    void AskForName(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        const std::string& initial, bool selectStem, std::function<void(std::optional<std::string>)> done)
    {
        NameDialog* dialog = OpenNameDialog(parent, title, confirmLabel, initial, std::move(done));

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
        gtk_editable_select_region(GTK_EDITABLE(dialog->entry), 0, end);
    }

    void AskForLocation(GtkWindow* parent, const std::string& title, const std::string& initial, const std::string& cwd,
        std::function<void(std::optional<std::string>)> done)
    {
        NameDialog* dialog = OpenNameDialog(parent, title, "_Go", initial, std::move(done));
        dialog->cwd = cwd;
        gtk_editable_set_width_chars(GTK_EDITABLE(dialog->entry), 48);

        // Tab would move the focus; caught first, it completes instead.
        GtkEventController* tab = gtk_event_controller_key_new();
        gtk_event_controller_set_propagation_phase(tab, GTK_PHASE_CAPTURE);
        g_signal_connect(tab, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType state, gpointer data) -> gboolean {
            if ((keyval == GDK_KEY_Tab || keyval == GDK_KEY_KP_Tab) && !(state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_ALT_MASK)))
            {
                CompleteFolder(static_cast<NameDialog*>(data));
                return TRUE;
            }
            return FALSE;
        }), dialog);
        gtk_widget_add_controller(dialog->window, tab);

        // The cursor goes to the end, ready for a child's name.
        gtk_editable_set_position(GTK_EDITABLE(dialog->entry), -1);
    }

    namespace
    {
        using FieldsCallback = std::function<void(std::optional<std::vector<std::string>>)>;

        struct FieldsDialog
        {
            GtkWidget* window;
            GtkWidget* confirm;
            std::vector<GtkWidget*> entries;
            std::vector<Field> fields;
            FieldsCallback done;
            bool answered{false};
        };

        std::vector<std::string> Values(FieldsDialog* dialog)
        {
            std::vector<std::string> values;
            for (GtkWidget* entry : dialog->entries)
            {
                g_autofree char* text = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry))));
                values.emplace_back(text);
            }
            return values;
        }

        bool Complete(FieldsDialog* dialog)
        {
            const auto values = Values(dialog);
            for (size_t i = 0; i < values.size(); ++i)
            {
                if (dialog->fields[i].required && values[i].empty())
                {
                    return false;
                }
            }
            return true;
        }

        void Finish(FieldsDialog* dialog, bool accepted)
        {
            if (dialog->answered || (accepted && !Complete(dialog)))
            {
                return;
            }
            dialog->answered = true;
            dialog->done(accepted ? std::optional{Values(dialog)} : std::nullopt);
            gtk_window_destroy(GTK_WINDOW(dialog->window));
        }
    }

    void AskForFields(GtkWindow* parent, const std::string& title, const std::string& confirmLabel,
        std::vector<Field> fields, std::function<void(std::optional<std::vector<std::string>>)> done)
    {
        auto* dialog = new FieldsDialog{};
        dialog->fields = std::move(fields);
        dialog->done = std::move(done);

        dialog->window = gtk_window_new();
        GtkWindow* window = GTK_WINDOW(dialog->window);
        gtk_window_set_transient_for(window, parent);
        gtk_window_set_modal(window, TRUE);
        gtk_window_set_resizable(window, FALSE);
        gtk_window_set_title(window, title.c_str());
        g_object_set_data_full(G_OBJECT(window), "gibson-dialog", dialog, [](gpointer data) {
            auto* dialog = static_cast<FieldsDialog*>(data);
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
        dialog->confirm = gtk_button_new_with_mnemonic(confirmLabel.c_str());
        gtk_widget_add_css_class(dialog->confirm, "suggested-action");
        gtk_header_bar_pack_start(GTK_HEADER_BAR(header), cancel);
        gtk_header_bar_pack_end(GTK_HEADER_BAR(header), dialog->confirm);
        gtk_window_set_titlebar(window, header);

        GtkWidget* grid = gtk_grid_new();
        gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
        gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
        gtk_widget_set_margin_start(grid, 18);
        gtk_widget_set_margin_end(grid, 18);
        gtk_widget_set_margin_top(grid, 18);
        gtk_widget_set_margin_bottom(grid, 18);
        for (size_t i = 0; i < dialog->fields.size(); ++i)
        {
            const Field& field = dialog->fields[i];
            GtkWidget* label = gtk_label_new_with_mnemonic(field.label.c_str());
            gtk_label_set_xalign(GTK_LABEL(label), 1);
            gtk_widget_add_css_class(label, "dim-label");
            GtkWidget* entry = gtk_entry_new();
            gtk_editable_set_text(GTK_EDITABLE(entry), field.initial.c_str());
            gtk_entry_set_placeholder_text(GTK_ENTRY(entry), field.placeholder.c_str());
            gtk_editable_set_width_chars(GTK_EDITABLE(entry), 40);
            gtk_widget_set_hexpand(entry, TRUE);
            gtk_label_set_mnemonic_widget(GTK_LABEL(label), entry);
            gtk_grid_attach(GTK_GRID(grid), label, 0, static_cast<int>(i), 1, 1);
            gtk_grid_attach(GTK_GRID(grid), entry, 1, static_cast<int>(i), 1, 1);
            dialog->entries.push_back(entry);

            g_signal_connect(entry, "activate", G_CALLBACK(+[](GtkEntry*, gpointer data) {
                Finish(static_cast<FieldsDialog*>(data), true);
            }), dialog);
            g_signal_connect(entry, "changed", G_CALLBACK(+[](GtkEditable*, gpointer data) {
                auto* dialog = static_cast<FieldsDialog*>(data);
                gtk_widget_set_sensitive(dialog->confirm, Complete(dialog));
            }), dialog);
        }
        gtk_window_set_child(window, grid);
        gtk_widget_set_sensitive(dialog->confirm, Complete(dialog));

        g_signal_connect(cancel, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            Finish(static_cast<FieldsDialog*>(data), false);
        }), dialog);
        g_signal_connect(dialog->confirm, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            Finish(static_cast<FieldsDialog*>(data), true);
        }), dialog);

        GtkEventController* keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType, gpointer data) -> gboolean {
            if (keyval == GDK_KEY_Escape)
            {
                Finish(static_cast<FieldsDialog*>(data), false);
                return TRUE;
            }
            return FALSE;
        }), dialog);
        gtk_widget_add_controller(dialog->window, keys);

        gtk_window_present(window);
        if (!dialog->entries.empty())
        {
            gtk_widget_grab_focus(dialog->entries.front());
        }
    }

    void CopyToClipboard(GtkWidget* widget, const std::string& text)
    {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(widget), text.c_str());
    }
}
