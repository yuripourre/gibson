#include "ContextMenu.h"

namespace Gibson
{
    void ShowContextMenu(GtkWidget* parent, double x, double y, const Menu& items)
    {
        g_autoptr(GMenu) menu = g_menu_new();
        for (const MenuSection& group : items)
        {
            g_autoptr(GMenu) section = g_menu_new();
            for (const MenuItem& item : group)
            {
                g_menu_append(section, item.label.c_str(), ("scene." + item.action).c_str());
            }
            g_menu_append_section(menu, nullptr, G_MENU_MODEL(section));
        }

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
}
