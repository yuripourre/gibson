#include "NameDialog.h"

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
}
