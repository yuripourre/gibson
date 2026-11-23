#include "FormDialog.h"

namespace Gibson
{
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
            for (size_t i = 0; i < dialog->entries.size(); ++i)
            {
                GtkWidget* entry = dialog->entries[i];
                if (GTK_IS_CHECK_BUTTON(entry))
                {
                    values.emplace_back(gtk_check_button_get_active(GTK_CHECK_BUTTON(entry)) ? "1" : "");
                    continue;
                }
                if (dialog->fields[i].secret)
                {
                    values.emplace_back(gtk_editable_get_text(GTK_EDITABLE(entry)));
                    continue;
                }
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
        // Not modal: GNOME attaches modal dialogs to their parent's top edge, and
        // the parent is the whole desktop. A transient one is centered over it.
        gtk_window_set_modal(window, FALSE);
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

        // The buttons are in the window itself, under the fields: a title bar is
        // the window manager's to draw, and the desktop's dialogs may get none.
        GtkWidget* cancel = gtk_button_new_with_mnemonic("_Cancel");
        dialog->confirm = gtk_button_new_with_mnemonic(confirmLabel.c_str());
        gtk_widget_add_css_class(dialog->confirm, "suggested-action");
        GtkWidget* buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_halign(buttons, GTK_ALIGN_END);
        gtk_widget_set_margin_top(buttons, 6);
        gtk_box_append(GTK_BOX(buttons), cancel);
        gtk_box_append(GTK_BOX(buttons), dialog->confirm);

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
            if (field.checkbox)
            {
                GtkWidget* check = gtk_check_button_new_with_mnemonic(field.label.c_str());
                gtk_check_button_set_active(GTK_CHECK_BUTTON(check), field.initial == "1");
                gtk_widget_set_tooltip_text(check, field.placeholder.c_str());
                gtk_grid_attach(GTK_GRID(grid), check, 1, static_cast<int>(i), 1, 1);
                dialog->entries.push_back(check);
                continue;
            }
            GtkWidget* label = gtk_label_new_with_mnemonic(field.label.c_str());
            gtk_label_set_xalign(GTK_LABEL(label), 1);
            gtk_widget_add_css_class(label, "dim-label");
            GtkWidget* entry = gtk_entry_new();
            gtk_editable_set_text(GTK_EDITABLE(entry), field.initial.c_str());
            gtk_entry_set_placeholder_text(GTK_ENTRY(entry), field.placeholder.c_str());
            gtk_editable_set_width_chars(GTK_EDITABLE(entry), 40);
            if (field.secret)
            {
                gtk_entry_set_visibility(GTK_ENTRY(entry), FALSE);
                gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_PASSWORD);
            }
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
        gtk_grid_attach(GTK_GRID(grid), buttons, 0, static_cast<int>(dialog->fields.size()), 2, 1);
        gtk_window_set_child(window, grid);
        gtk_window_set_default_widget(window, dialog->confirm);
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
}
