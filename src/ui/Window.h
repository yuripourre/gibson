#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
#ifdef _WIN32
    class WinDesktop;
#endif

    // The toplevel: a GtkGLArea for the scene with a native hover card laid
    // over it. Input arrives in logical (widget) coordinates.
    class Window
    {
    public:
        struct Callbacks
        {
            std::function<void(bool useEs)> realize;
            std::function<void()> unrealize;
            std::function<void(int width, int height)> resize; // device pixels
            std::function<void(int width, int height)> render; // device pixels
            std::function<void(double x, double y)> motion;
            std::function<void()> leave;
            std::function<void(double x, double y)> click;
            std::function<void(double x, double y)> doubleClick;
            std::function<void(double x, double y)> contextMenu;
            std::function<void()> back;
            // A drag starting at (x, y) (1 = left, 2 = middle), then pointer
            // movement while the button is held, then the release.
            std::function<void(int button, double x, double y)> dragBegin;
            std::function<void(int button, double x, double y, double dx, double dy)> drag;
            std::function<void(int button)> dragEnd;
            std::function<void(double steps, bool shift)> scroll;
            std::function<bool(guint keyval, GdkModifierType state)> key;
            std::function<void(guint keyval)> keyReleased;
            // The window lost focus, so held keys will never see their release.
            std::function<void()> focusLost;
            // Files (as uris) or text dropped at (x, y); returns whether taken.
            std::function<bool(double x, double y, const std::vector<std::string>& items)> drop;
            // Something is being dragged over (x, y): the file uris when the
            // source says (empty when not yet). Returns whether a drop would be taken.
            std::function<bool(double x, double y, const std::vector<std::string>& items)> dragOver;
            std::function<void()> dragLeave;
        };

        Window(GtkApplication* app, bool windowed, Callbacks callbacks);
        ~Window();

        GtkWindow* Gtk() const { return GTK_WINDOW(m_window); }
        GtkWidget* Area() const { return m_area; }
        GtkWidget* Overlay() const { return m_overlay; }
        int Width() const { return gtk_widget_get_width(m_area); }
        int Height() const { return gtk_widget_get_height(m_area); }

        void QueueRender() { gtk_gl_area_queue_render(GTK_GL_AREA(m_area)); }
        void MakeCurrent() { gtk_gl_area_make_current(GTK_GL_AREA(m_area)); }

        // A small native card whose bottom center sits at (x, y).
        void ShowCard(const std::string& title, const std::string& detail, double x, double y);
        void HideCard();
        void SetDark(bool dark);
        // Named cursor on the scene ("grab", "grabbing", …); empty restores the default.
        void SetCursor(const std::string& name);

        // A windowed Gibson fills the screen. The desktop ignores both.
        void EnterFullscreen();
        void LeaveFullscreen();
        bool IsFullscreen() const { return m_fullscreen; }

#ifdef _WIN32
        // Being the Windows desktop (no GNOME extension does it); null when windowed.
        WinDesktop* Desktop() const { return m_desktop.get(); }
#endif

    private:
        GtkWidget* m_window{};
        GtkWidget* m_overlay{};
        GtkWidget* m_area{};
        GtkWidget* m_card{};
        GtkWidget* m_cardTitle{};
        GtkWidget* m_cardDetail{};
        Callbacks m_callbacks;
        bool m_windowed{false};
        // Asked for, and what the compositor has applied.
        bool m_fullscreen{false};
        int m_pixelWidth{}, m_pixelHeight{};
        double m_dragX{}, m_dragY{};
        int m_dragButton{};
        std::string m_cursor;
#ifdef _WIN32
        std::unique_ptr<WinDesktop> m_desktop;
#endif
    };
}
