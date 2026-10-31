#include "ContextMenu.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr int AnchorSize = 1;

        GtkWidget* g_openPopover{};
        GtkWidget* g_openAnchor{};

        void ClearOpenMenu()
        {
            if (g_openPopover != nullptr)
            {
                gtk_popover_popdown(GTK_POPOVER(g_openPopover));
            }
        }

        void UnparentMenuWidgets(GtkWidget* popover, GtkWidget* anchor)
        {
            if (popover != nullptr && gtk_widget_get_parent(popover) != nullptr)
            {
                gtk_widget_unparent(popover);
            }
            if (anchor != nullptr && gtk_widget_get_parent(anchor) != nullptr)
            {
                gtk_widget_unparent(anchor);
            }
            if (popover == g_openPopover)
            {
                g_openPopover = nullptr;
                g_openAnchor = nullptr;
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

        const int overlayWidth = gtk_widget_get_width(overlay);
        const int overlayHeight = gtk_widget_get_height(overlay);
        const int maxStart = std::max(0, overlayWidth - AnchorSize);
        const int maxTop = std::max(0, overlayHeight - AnchorSize);
        const int marginStart = std::clamp(static_cast<int>(x), 0, maxStart);
        const int marginTop = std::clamp(static_cast<int>(y), 0, maxTop);

        GtkWidget* anchor = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_size_request(anchor, AnchorSize, AnchorSize);
        gtk_widget_set_halign(anchor, GTK_ALIGN_START);
        gtk_widget_set_valign(anchor, GTK_ALIGN_START);
        gtk_widget_set_margin_start(anchor, marginStart);
        gtk_widget_set_margin_top(anchor, marginTop);
        gtk_widget_set_can_target(anchor, FALSE);
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), anchor);

        GtkWidget* popover = gtk_popover_menu_new_from_model(G_MENU_MODEL(menu));
        gtk_widget_set_parent(popover, anchor);
        gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
        gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
        const GdkRectangle rect{0, 0, AnchorSize, AnchorSize};
        gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
        gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_BOTTOM);
        gtk_widget_set_halign(popover, GTK_ALIGN_START);
        gtk_widget_set_valign(popover, GTK_ALIGN_START);

        g_openPopover = popover;
        g_openAnchor = anchor;
        g_object_set_data(G_OBJECT(popover), "gibson-menu-anchor", anchor);

        g_signal_connect(popover, "closed", G_CALLBACK(+[](GtkPopover* popover, gpointer) {
            g_idle_add_once(
                [](gpointer data) {
                    auto* widget = GTK_WIDGET(data);
                    auto* anchorWidget = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(widget), "gibson-menu-anchor"));
                    UnparentMenuWidgets(widget, anchorWidget);
                },
                popover);
        }),
            nullptr);

        gtk_popover_popup(GTK_POPOVER(popover));
    }
}
