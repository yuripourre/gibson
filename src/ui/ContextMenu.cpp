#include "ContextMenu.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr int PointerRectSize = 1;

        GtkWidget* g_openPopover{};

        void ClearOpenMenu()
        {
            if (g_openPopover != nullptr)
            {
                gtk_popover_popdown(GTK_POPOVER(g_openPopover));
            }
        }

        void UnparentMenu(GtkWidget* popover)
        {
            if (popover != nullptr && gtk_widget_get_parent(popover) != nullptr)
            {
                gtk_widget_unparent(popover);
            }
            if (popover == g_openPopover)
            {
                g_openPopover = nullptr;
            }
        }
    }

    void ShowContextMenu(GtkWidget* overlay, double x, double y, const Menu& items)
    {
        ClearOpenMenu();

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

        const int maxX = std::max(0, gtk_widget_get_width(overlay) - PointerRectSize);
        const int maxY = std::max(0, gtk_widget_get_height(overlay) - PointerRectSize);
        const GdkRectangle rect{std::clamp(static_cast<int>(x), 0, maxX), std::clamp(static_cast<int>(y), 0, maxY), PointerRectSize, PointerRectSize};

        GtkWidget* popover = gtk_popover_menu_new_from_model(G_MENU_MODEL(menu));
        gtk_widget_set_parent(popover, overlay);
        gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
        gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
        gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
        gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_BOTTOM);
        gtk_widget_set_halign(popover, GTK_ALIGN_START);

        g_openPopover = popover;

        g_signal_connect(popover, "closed", G_CALLBACK(+[](GtkPopover* popover, gpointer) {
            g_idle_add_once(
                [](gpointer data) {
                    UnparentMenu(GTK_WIDGET(data));
                },
                popover);
        }),
            nullptr);

        gtk_popover_popup(GTK_POPOVER(popover));
    }
}
