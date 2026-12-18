#include "Window.h"

#ifdef _WIN32
#include "win/DesktopWindow.h"
#endif

#include <algorithm>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr int WindowedWidth = 1280;
        constexpr int WindowedHeight = 800;
        constexpr guint BackButton = 8;

        // A uri list, one item a line. '#' lines are comments. A lone address is one item.
        std::vector<std::string> DropLines(const std::string& text)
        {
            std::vector<std::string> items;
            g_auto(GStrv) lines = g_strsplit(text.c_str(), "\n", -1);
            for (char** line = lines; line && *line; ++line)
            {
                for (char* p = *line; *p != '\0'; ++p)
                {
                    if (*p == '\r')
                    {
                        *p = '\0';
                    }
                }
                g_strstrip(*line);
                if ((*line)[0] == '\0' || (*line)[0] == '#')
                {
                    continue;
                }
                items.emplace_back(*line);
            }
            return items;
        }

        std::vector<std::string> ItemsOf(const GValue* value)
        {
            std::vector<std::string> items;
            if (value == nullptr)
            {
                return items;
            }
            if (G_VALUE_HOLDS(value, G_TYPE_STRING))
            {
                return DropLines(g_value_get_string(value));
            }
            if (G_VALUE_HOLDS(value, GDK_TYPE_FILE_LIST))
            {
                for (GSList* link = static_cast<GSList*>(g_value_get_boxed(value)); link != nullptr; link = link->next)
                {
                    g_autofree char* uri = g_file_get_uri(G_FILE(link->data));
                    if (uri != nullptr)
                    {
                        items.emplace_back(uri);
                    }
                }
            }
            return items;
        }

        constexpr const char* Css = R"(
.gibson-card {
  border-radius: 12px;
  padding: 8px 12px;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.25);
}
.gibson-card.dark { background: rgba(46, 48, 53, 0.95); color: #f0eeea; }
.gibson-card.light { background: rgba(255, 253, 249, 0.96); color: #33312d; }
.gibson-card .title { font-weight: bold; }
.gibson-card .detail { opacity: 0.7; font-size: smaller; }
.gibson-menu { padding: 4px; }
.gibson-menu button {
  background: none;
  box-shadow: none;
  border: none;
  padding: 4px 10px;
  border-radius: 6px;
  color: inherit;
}
.gibson-menu button:hover,
.gibson-menu button:focus { background: alpha(currentColor, 0.12); }
.gibson-menu separator {
  background: alpha(currentColor, 0.22);
  min-height: 1px;
  margin: 4px 6px;
}
.gibson-player { padding: 8px; }
.gibson-player .screen {
  background: rgba(0, 0, 0, 0.55);
  border-radius: 8px;
}
.gibson-player button {
  background: none;
  box-shadow: none;
  border: none;
  padding: 4px 8px;
  border-radius: 6px;
  color: inherit;
}
.gibson-player button:hover,
.gibson-player button:focus { background: alpha(currentColor, 0.12); }
.gibson-player .picker {
  background: none;
  box-shadow: none;
  border: none;
  border-radius: 8px;
  color: inherit;
}
.gibson-player .picker:hover { background: alpha(currentColor, 0.08); }
.gibson-player .time { font-variant-numeric: tabular-nums; }
.gibson-player .handle { cursor: grab; }
.gibson-player .handle:active { cursor: grabbing; }
)";

        Window* Self(gpointer data)
        {
            return static_cast<Window*>(data);
        }
    }

    Window::Window(GtkApplication* app, bool windowed, Callbacks callbacks)
        : m_callbacks{std::move(callbacks)}
        , m_windowed{windowed}
    {
        m_window = gtk_application_window_new(app);
        GtkWindow* window = GTK_WINDOW(m_window);
        gtk_window_set_title(window, "Gibson");
        gtk_window_set_default_size(window, WindowedWidth, WindowedHeight);
        if (!windowed)
        {
            // The GNOME extension turns this window into the desktop and places it.
            gtk_window_set_decorated(window, FALSE);
#ifdef _WIN32
            // No extension on Windows: Gibson places itself (win/DesktopWindow),
            // and holds the window at that size whatever GTK asks for.
            m_desktop = std::make_unique<WinDesktop>();
            g_signal_connect(m_window, "realize", G_CALLBACK(+[](GtkWidget* widget, gpointer data) {
                auto* self = Self(data);
                self->m_desktop->Attach(GTK_WINDOW(widget));
                GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(widget));
                g_signal_connect_after(surface, "compute-size", G_CALLBACK(+[](GdkToplevel* toplevel, GdkToplevelSize* size, gpointer data) {
                    int width = 0;
                    int height = 0;
                    if (Self(data)->m_desktop->LogicalSize(GDK_SURFACE(toplevel), width, height))
                    {
                        gdk_toplevel_size_set_size(size, width, height);
                    }
                }), data);
            }), this);
            // Alt+F4 does not close the desktop.
            g_signal_connect(m_window, "close-request", G_CALLBACK(+[](GtkWindow*, gpointer) -> gboolean { return TRUE; }), nullptr);
#else
            // GTK caps a Wayland window at the compositor's suggested bounds (the
            // work area, which excludes the top bar); the desktop must cover the
            // whole monitor, so override the size GTK computes.
            g_signal_connect(m_window, "realize", G_CALLBACK(+[](GtkWidget* widget, gpointer) {
                GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(widget));
                g_signal_connect_after(surface, "compute-size", G_CALLBACK(+[](GdkToplevel* toplevel, GdkToplevelSize* size, gpointer) {
                    GdkSurface* surface = GDK_SURFACE(toplevel);
                    GdkDisplay* display = gdk_surface_get_display(surface);
                    GdkMonitor* monitor = gdk_display_get_monitor_at_surface(display, surface);
                    g_autoptr(GdkMonitor) first = monitor ? nullptr : GDK_MONITOR(g_list_model_get_item(gdk_display_get_monitors(display), 0));
                    if (GdkMonitor* target = monitor ? monitor : first)
                    {
                        GdkRectangle geometry;
                        gdk_monitor_get_geometry(target, &geometry);
                        gdk_toplevel_size_set_size(size, geometry.width, geometry.height);
                    }
                }), nullptr);
            }), nullptr);
#endif
        }
        else
        {
            // The compositor can leave full screen on its own; keep Esc in step with that.
            g_signal_connect(m_window, "notify::fullscreened", G_CALLBACK(+[](GObject* object, GParamSpec*, gpointer data) {
                Self(data)->m_fullscreen = gtk_window_is_fullscreen(GTK_WINDOW(object));
            }), this);
        }

        GtkCssProvider* css = gtk_css_provider_new();
        gtk_css_provider_load_from_string(css, Css);
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_object_unref(css);

        m_overlay = gtk_overlay_new();
        gtk_window_set_child(window, m_overlay);

        m_area = gtk_gl_area_new();
        GtkGLArea* area = GTK_GL_AREA(m_area);
        gtk_gl_area_set_allowed_apis(area, static_cast<GdkGLAPI>(GDK_GL_API_GL | GDK_GL_API_GLES));
        // Frames are drawn only when something changes.
        gtk_gl_area_set_auto_render(area, FALSE);
        gtk_gl_area_set_has_depth_buffer(area, FALSE);
        gtk_gl_area_set_has_stencil_buffer(area, FALSE);
        gtk_widget_set_focusable(m_area, TRUE);
        gtk_widget_set_hexpand(m_area, TRUE);
        gtk_widget_set_vexpand(m_area, TRUE);
        gtk_overlay_set_child(GTK_OVERLAY(m_overlay), m_area);

        g_signal_connect(m_area, "realize", G_CALLBACK(+[](GtkGLArea* area, gpointer data) {
            gtk_gl_area_make_current(area);
            if (GError* error = gtk_gl_area_get_error(area))
            {
                std::cerr << "GL context failed: " << error->message << std::endl;
                return;
            }
            GdkGLContext* context = gtk_gl_area_get_context(area);
            int major = 0;
            int minor = 0;
            gdk_gl_context_get_version(context, &major, &minor);
            const bool es = gdk_gl_context_get_use_es(context);
            std::cout << "GL " << (es ? "ES " : "") << major << "." << minor << std::endl;
            Self(data)->m_callbacks.realize(es);
        }), this);
        g_signal_connect(m_area, "unrealize", G_CALLBACK(+[](GtkGLArea* area, gpointer data) {
            gtk_gl_area_make_current(area);
            if (gtk_gl_area_get_error(area) == nullptr)
            {
                Self(data)->m_callbacks.unrealize();
            }
        }), this);
        g_signal_connect(m_area, "resize", G_CALLBACK(+[](GtkGLArea*, int width, int height, gpointer data) {
            auto* self = Self(data);
            self->m_pixelWidth = width;
            self->m_pixelHeight = height;
            std::cout << "surface " << width << "x" << height << " px" << std::endl;
            self->m_callbacks.resize(width, height);
        }), this);
        g_signal_connect(m_area, "render", G_CALLBACK(+[](GtkGLArea*, GdkGLContext*, gpointer data) -> gboolean {
            auto* self = Self(data);
            if (self->m_pixelWidth > 0 && self->m_pixelHeight > 0)
            {
                self->m_callbacks.render(self->m_pixelWidth, self->m_pixelHeight);
#ifdef _WIN32
                if (self->m_desktop)
                {
                    self->m_desktop->FirstFrame();
                }
#endif
            }
            return TRUE;
        }), this);

        // Pointer motion and leave.
        GtkEventController* motion = gtk_event_controller_motion_new();
        g_signal_connect(motion, "motion", G_CALLBACK(+[](GtkEventControllerMotion*, double x, double y, gpointer data) {
            Self(data)->m_callbacks.motion(x, y);
        }), this);
        g_signal_connect(motion, "leave", G_CALLBACK(+[](GtkEventControllerMotion*, gpointer data) {
            Self(data)->m_callbacks.leave();
        }), this);
        gtk_widget_add_controller(m_area, motion);

        // Left click / double click. A drag past the threshold cancels the click.
        GtkGesture* primary = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(primary), GDK_BUTTON_PRIMARY);
        g_signal_connect(primary, "pressed", G_CALLBACK(+[](GtkGestureClick* gesture, int nPress, double x, double y, gpointer data) {
            gtk_widget_grab_focus(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture)));
            if (nPress == 2)
            {
                Self(data)->m_callbacks.doubleClick(x, y);
            }
        }), this);
        g_signal_connect(primary, "released", G_CALLBACK(+[](GtkGestureClick*, int nPress, double x, double y, gpointer data) {
            if (nPress == 1)
            {
                Self(data)->m_callbacks.click(x, y);
            }
        }), this);
        gtk_widget_add_controller(m_area, GTK_EVENT_CONTROLLER(primary));

        GtkGesture* secondary = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(secondary), GDK_BUTTON_SECONDARY);
        g_signal_connect(secondary, "pressed", G_CALLBACK(+[](GtkGestureClick* gesture, int, double x, double y, gpointer data) {
            gtk_widget_grab_focus(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture)));
            Self(data)->m_callbacks.contextMenu(x, y);
        }), this);
        gtk_widget_add_controller(m_area, GTK_EVENT_CONTROLLER(secondary));

        GtkGesture* back = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(back), BackButton);
        g_signal_connect(back, "pressed", G_CALLBACK(+[](GtkGestureClick*, int, double, double, gpointer data) {
            Self(data)->m_callbacks.back();
        }), this);
        gtk_widget_add_controller(m_area, GTK_EVENT_CONTROLLER(back));

        // Drags with any button; left orbits and middle pans.
        GtkGesture* drag = gtk_gesture_drag_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(drag), 0);
        g_signal_connect(drag, "drag-begin", G_CALLBACK(+[](GtkGestureDrag* gesture, double x, double y, gpointer data) {
            auto* self = Self(data);
            self->m_dragX = self->m_dragY = 0;
            self->m_dragButton = static_cast<int>(gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)));
            if (self->m_dragButton == GDK_BUTTON_PRIMARY || self->m_dragButton == GDK_BUTTON_MIDDLE)
            {
                self->m_callbacks.dragBegin(self->m_dragButton == GDK_BUTTON_PRIMARY ? 1 : 2, x, y);
            }
        }), this);
        g_signal_connect(drag, "drag-update", G_CALLBACK(+[](GtkGestureDrag* gesture, double x, double y, gpointer data) {
            auto* self = Self(data);
            const double dx = x - self->m_dragX;
            const double dy = y - self->m_dragY;
            self->m_dragX = x;
            self->m_dragY = y;
            double startX = 0;
            double startY = 0;
            gtk_gesture_drag_get_start_point(gesture, &startX, &startY);
            if (self->m_dragButton == GDK_BUTTON_PRIMARY || self->m_dragButton == GDK_BUTTON_MIDDLE)
            {
                self->m_callbacks.drag(self->m_dragButton == GDK_BUTTON_PRIMARY ? 1 : 2, startX + x, startY + y, dx, dy);
            }
        }), this);
        g_signal_connect(drag, "drag-end", G_CALLBACK(+[](GtkGestureDrag*, double, double, gpointer data) {
            auto* self = Self(data);
            if (self->m_dragButton == GDK_BUTTON_PRIMARY || self->m_dragButton == GDK_BUTTON_MIDDLE)
            {
                self->m_callbacks.dragEnd(self->m_dragButton == GDK_BUTTON_PRIMARY ? 1 : 2);
            }
            self->m_dragButton = 0;
        }), this);
        gtk_widget_add_controller(m_area, GTK_EVENT_CONTROLLER(drag));

        // Some systems turn Shift+wheel into a horizontal scroll, so that axis
        // stands in for the wheel while Shift is held.
        GtkEventController* scroll = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
        g_signal_connect(scroll, "scroll", G_CALLBACK(+[](GtkEventControllerScroll* controller, double dx, double dy, gpointer data) -> gboolean {
            GdkEvent* event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller));
            const bool shift = event && (gdk_event_get_modifier_state(event) & GDK_SHIFT_MASK);
            const double steps = shift && dy == 0 ? dx : dy;
            if (steps == 0)
            {
                return FALSE;
            }
            Self(data)->m_callbacks.scroll(steps, shift);
            return TRUE;
        }), this);
        gtk_widget_add_controller(m_area, scroll);

        GtkEventController* keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType state, gpointer data) -> gboolean {
            return Self(data)->m_callbacks.key(keyval, state);
        }), this);
        g_signal_connect(keys, "key-released", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType, gpointer data) {
            Self(data)->m_callbacks.keyReleased(keyval);
        }), this);
        gtk_widget_add_controller(m_window, keys);
        g_signal_connect(m_window, "notify::is-active", G_CALLBACK(+[](GObject* window, GParamSpec*, gpointer data) {
            if (!gtk_window_is_active(GTK_WINDOW(window)))
            {
                Self(data)->m_callbacks.focusLost();
            }
        }), this);

        // Files from a file manager, or links and text from a browser.
        // A string (the uri list) comes first. The portal's file list fails to
        // convert when a drop lands on this window, and a drag of files carries both.
        GtkDropTarget* drop = gtk_drop_target_new(G_TYPE_INVALID, static_cast<GdkDragAction>(GDK_ACTION_COPY | GDK_ACTION_LINK));
        GType types[] = {G_TYPE_STRING, GDK_TYPE_FILE_LIST};
        gtk_drop_target_set_gtypes(drop, types, G_N_ELEMENTS(types));
        g_signal_connect(drop, "drop", G_CALLBACK(+[](GtkDropTarget*, const GValue* value, double x, double y, gpointer data) -> gboolean {
            const std::vector<std::string> items = ItemsOf(value);
            return !items.empty() && Self(data)->m_callbacks.drop(x, y, items);
        }), this);
        auto over = +[](GtkDropTarget* target, double x, double y, gpointer data) -> GdkDragAction {
            const std::vector<std::string> items = ItemsOf(gtk_drop_target_get_value(target));
            const auto& callback = Self(data)->m_callbacks.dragOver;
            const bool takes = !callback || callback(x, y, items);
            return takes ? static_cast<GdkDragAction>(GDK_ACTION_COPY) : static_cast<GdkDragAction>(0);
        };
        g_signal_connect(drop, "enter", G_CALLBACK(over), this);
        g_signal_connect(drop, "motion", G_CALLBACK(over), this);
        g_signal_connect(drop, "leave", G_CALLBACK(+[](GtkDropTarget*, gpointer data) {
            if (Self(data)->m_callbacks.dragLeave)
            {
                Self(data)->m_callbacks.dragLeave();
            }
        }), this);
        gtk_widget_add_controller(m_area, GTK_EVENT_CONTROLLER(drop));

        // Hover card, laid over the scene and ignored by the pointer.
        m_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_add_css_class(m_card, "gibson-card");
        gtk_widget_add_css_class(m_card, "dark");
        gtk_widget_set_halign(m_card, GTK_ALIGN_START);
        gtk_widget_set_valign(m_card, GTK_ALIGN_START);
        gtk_widget_set_can_target(m_card, FALSE);
        m_cardTitle = gtk_label_new(nullptr);
        gtk_widget_add_css_class(m_cardTitle, "title");
        gtk_label_set_xalign(GTK_LABEL(m_cardTitle), 0);
        gtk_label_set_ellipsize(GTK_LABEL(m_cardTitle), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(m_cardTitle), 40);
        m_cardDetail = gtk_label_new(nullptr);
        gtk_widget_add_css_class(m_cardDetail, "detail");
        gtk_label_set_xalign(GTK_LABEL(m_cardDetail), 0);
        gtk_box_append(GTK_BOX(m_card), m_cardTitle);
        gtk_box_append(GTK_BOX(m_card), m_cardDetail);
        gtk_widget_set_visible(m_card, FALSE);
        gtk_overlay_add_overlay(GTK_OVERLAY(m_overlay), m_card);

        gtk_window_present(window);
    }

    Window::~Window()
    {
        gtk_window_destroy(GTK_WINDOW(m_window));
    }

    void Window::EnterFullscreen()
    {
        if (!m_windowed)
        {
            return;
        }
        gtk_window_fullscreen(GTK_WINDOW(m_window));
        m_fullscreen = true;
    }

    void Window::LeaveFullscreen()
    {
        if (!m_windowed)
        {
            return;
        }
        gtk_window_unfullscreen(GTK_WINDOW(m_window));
        m_fullscreen = false;
    }

    void Window::ShowCard(const std::string& title, const std::string& detail, double x, double y)
    {
        gtk_label_set_text(GTK_LABEL(m_cardTitle), title.c_str());
        gtk_label_set_text(GTK_LABEL(m_cardDetail), detail.c_str());
        int width = 0, height = 0;
        gtk_widget_measure(m_card, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &width, nullptr, nullptr);
        gtk_widget_measure(m_card, GTK_ORIENTATION_VERTICAL, width, nullptr, &height, nullptr, nullptr);
        const int maxX = std::max(0, Width() - width);
        gtk_widget_set_margin_start(m_card, std::clamp(static_cast<int>(x - width / 2.0), 0, maxX));
        gtk_widget_set_margin_top(m_card, std::max(0, static_cast<int>(y - height - 10)));
        gtk_widget_set_visible(m_card, TRUE);
    }

    void Window::HideCard()
    {
        gtk_widget_set_visible(m_card, FALSE);
    }

    void Window::SetDark(bool dark)
    {
        gtk_widget_remove_css_class(m_card, dark ? "light" : "dark");
        gtk_widget_add_css_class(m_card, dark ? "dark" : "light");
    }

    void Window::SetCursor(const std::string& name)
    {
        if (name == m_cursor)
        {
            return;
        }
        m_cursor = name;
        gtk_widget_set_cursor_from_name(m_area, name.empty() ? nullptr : name.c_str());
    }
}
