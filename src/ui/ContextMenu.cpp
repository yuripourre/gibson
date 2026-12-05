#include "ContextMenu.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // Kept clear of the overlay's edges when the menu has to flip.
        constexpr int MenuEdgeGap = 8;
        constexpr GdkModifierType PointerButtons = static_cast<GdkModifierType>(GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK);

        struct OpenMenu
        {
            GtkWidget* overlay{};
            GtkWidget* menu{};
            guint tick{};
        };

        OpenMenu* g_menu{};
        // Set by the item's click, before its action runs, when the item names a uri of its own.
        std::string g_actionUri;

        bool MenuDark(GtkWidget* overlay)
        {
            for (GtkWidget* child = gtk_widget_get_first_child(overlay); child != nullptr; child = gtk_widget_get_next_sibling(child))
            {
                if (gtk_widget_has_css_class(child, "light"))
                {
                    return false;
                }
                if (gtk_widget_has_css_class(child, "dark"))
                {
                    return true;
                }
            }
            return true;
        }

        void FocusFirstItem(GtkWidget* menu)
        {
            for (GtkWidget* child = gtk_widget_get_first_child(menu); child != nullptr; child = gtk_widget_get_next_sibling(child))
            {
                if (GTK_IS_BUTTON(child) && gtk_widget_grab_focus(child))
                {
                    return;
                }
            }
        }

        // The menu opens under the pointer. It stays inert until that button is
        // released, so the release does not activate the item it lands on.
        gboolean ArmWhenReleased(GtkWidget* overlay, GdkFrameClock*, gpointer data)
        {
            auto* open = static_cast<OpenMenu*>(data);
            if (g_menu != open)
            {
                return G_SOURCE_REMOVE;
            }
            GdkSeat* seat = gdk_display_get_default_seat(gtk_widget_get_display(overlay));
            GdkDevice* pointer = seat != nullptr ? gdk_seat_get_pointer(seat) : nullptr;
            if (pointer != nullptr && (gdk_device_get_modifier_state(pointer) & PointerButtons) != 0)
            {
                return G_SOURCE_CONTINUE;
            }
            open->tick = 0;
            gtk_widget_set_sensitive(open->menu, TRUE);
            FocusFirstItem(open->menu);
            return G_SOURCE_REMOVE;
        }
    }

    MenuOrigin MenuOriginAt(int pointerX, int pointerY, int menuWidth, int menuHeight, int boundsWidth, int boundsHeight)
    {
        int x = std::max(0, pointerX);
        int y = std::max(0, pointerY);
        const int limitX = std::max(0, boundsWidth - MenuEdgeGap);
        const int limitY = std::max(0, boundsHeight - MenuEdgeGap);
        if (x + menuWidth > limitX)
        {
            x = std::max(0, pointerX - menuWidth);
        }
        if (y + menuHeight > limitY)
        {
            y = std::max(0, pointerY - menuHeight);
        }
        x = std::clamp(x, 0, std::max(0, boundsWidth - menuWidth));
        y = std::clamp(y, 0, std::max(0, boundsHeight - menuHeight));
        return {x, y};
    }

    bool ContextMenuOpen()
    {
        return g_menu != nullptr;
    }

    std::string TakeMenuActionUri()
    {
        std::string uri = std::move(g_actionUri);
        g_actionUri.clear();
        return uri;
    }

    void CloseContextMenu()
    {
        if (g_menu == nullptr)
        {
            return;
        }
        OpenMenu* open = g_menu;
        g_menu = nullptr;
        if (open->tick != 0)
        {
            gtk_widget_remove_tick_callback(open->overlay, open->tick);
        }
        gtk_widget_set_visible(open->menu, FALSE);
        GtkWidget* overlay = open->overlay;
        GtkWidget* menu = open->menu;
        delete open;
        // After the click or key that closed it has finished with the widget.
        g_idle_add_once([](gpointer data) {
            auto* widget = GTK_WIDGET(data);
            if (gtk_widget_get_parent(widget) != nullptr)
            {
                gtk_widget_unparent(widget);
            }
        }, menu);
        if (GtkWidget* child = gtk_overlay_get_child(GTK_OVERLAY(overlay)))
        {
            gtk_widget_grab_focus(child);
        }
    }

    void ShowContextMenu(GtkWidget* overlay, double x, double y, const Menu& items)
    {
        CloseContextMenu();

        bool any = false;
        for (const MenuSection& group : items)
        {
            any = any || !group.empty();
        }
        if (!any)
        {
            return;
        }

        GtkWidget* menu = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_add_css_class(menu, "gibson-card");
        gtk_widget_add_css_class(menu, "gibson-menu");
        gtk_widget_add_css_class(menu, MenuDark(overlay) ? "dark" : "light");
        gtk_widget_set_halign(menu, GTK_ALIGN_START);
        gtk_widget_set_valign(menu, GTK_ALIGN_START);
        // Inert until the button that opened it is released.
        gtk_widget_set_sensitive(menu, FALSE);

        bool firstSection = true;
        for (const MenuSection& group : items)
        {
            if (group.empty())
            {
                continue;
            }
            if (!firstSection)
            {
                gtk_box_append(GTK_BOX(menu), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
            }
            firstSection = false;
            for (const MenuItem& item : group)
            {
                GtkWidget* button = gtk_button_new_with_mnemonic(item.label.c_str());
                gtk_widget_set_halign(button, GTK_ALIGN_FILL);
                if (GtkWidget* label = gtk_button_get_child(GTK_BUTTON(button)))
                {
                    gtk_label_set_xalign(GTK_LABEL(label), 0);
                }
                // Before the action: an item that names a job acts on that job, not on the pile.
                auto* chosen = new std::string(item.uri);
                g_signal_connect_data(button, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) { g_actionUri = *static_cast<std::string*>(data); }), chosen,
                    [](gpointer data, GClosure*) { delete static_cast<std::string*>(data); }, static_cast<GConnectFlags>(0));
                gtk_actionable_set_action_name(GTK_ACTIONABLE(button), ("scene." + item.action).c_str());
                g_signal_connect_after(button, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { CloseContextMenu(); }), nullptr);
                gtk_box_append(GTK_BOX(menu), button);
            }
        }

        GtkEventController* keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType, gpointer data) -> gboolean {
            auto* widget = GTK_WIDGET(data);
            if (keyval == GDK_KEY_Escape)
            {
                CloseContextMenu();
                return TRUE;
            }
            if (keyval == GDK_KEY_Down || keyval == GDK_KEY_KP_Down)
            {
                gtk_widget_child_focus(widget, GTK_DIR_TAB_FORWARD);
                return TRUE;
            }
            if (keyval == GDK_KEY_Up || keyval == GDK_KEY_KP_Up)
            {
                gtk_widget_child_focus(widget, GTK_DIR_TAB_BACKWARD);
                return TRUE;
            }
            return FALSE;
        }), menu);
        gtk_widget_add_controller(menu, keys);

        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), menu);
        int width = 0;
        int height = 0;
        gtk_widget_measure(menu, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &width, nullptr, nullptr);
        gtk_widget_measure(menu, GTK_ORIENTATION_VERTICAL, width, nullptr, &height, nullptr, nullptr);
        const MenuOrigin origin = MenuOriginAt(static_cast<int>(x), static_cast<int>(y), width, height, gtk_widget_get_width(overlay), gtk_widget_get_height(overlay));
        gtk_widget_set_margin_start(menu, origin.x);
        gtk_widget_set_margin_top(menu, origin.y);

        g_menu = new OpenMenu{overlay, menu, 0};
        g_menu->tick = gtk_widget_add_tick_callback(overlay, ArmWhenReleased, g_menu, nullptr);
    }
}
