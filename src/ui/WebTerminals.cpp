#include "WebTerminals.h"

#include "ShellBridge.h"
#include "Sharing.h"
#include "WebWindows.h"
#include "Window.h"
#include "sharing/ShareNotifier.h"

#ifndef _WIN32
#include "Qr.h"
#include "WebAuth.h"
#include "WebServer.h"

#include <glib/gstdio.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/stat.h>

#include <fstream>
#include <iostream>
#include <vector>
#endif

namespace Gibson
{
#ifdef _WIN32
    WebTerminals::WebTerminals(AppContext& app)
        : m_app{app}
    {
    }
    WebTerminals::~WebTerminals() = default;
    void WebTerminals::Start() {}
    bool WebTerminals::Active() const { return false; }
    bool WebTerminals::Available() const { return false; }
    void WebTerminals::Toggle() {}
    void WebTerminals::Register(ActionRegistry&) {}
    bool WebTerminals::ShowQr() { return false; }
    void WebTerminals::SetWindows(const std::vector<OpenWindow>&) {}
    bool WebTerminals::Enable(bool) { return false; }
    void WebTerminals::Disable() {}
#else
    namespace
    {
        // The addresses of this computer other computers can reach.
        std::vector<std::string> LanAddresses()
        {
            std::vector<std::string> found;
            ifaddrs* list = nullptr;
            if (getifaddrs(&list) != 0)
            {
                return found;
            }
            for (const ifaddrs* item = list; item; item = item->ifa_next)
            {
                if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET || (item->ifa_flags & IFF_LOOPBACK) || !(item->ifa_flags & IFF_UP))
                {
                    continue;
                }
                char text[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(item->ifa_addr)->sin_addr, text, sizeof text);
                found.push_back(text);
            }
            freeifaddrs(list);
            return found;
        }
    }

    WebTerminals::WebTerminals(AppContext& app)
        : m_app{app}
    {
    }

    WebTerminals::~WebTerminals()
    {
        if (m_server)
        {
            m_server->Stop();
        }
        m_server.reset();
        m_windows.reset();
    }

    void WebTerminals::SetWindows(const std::vector<OpenWindow>& windows)
    {
        m_lastWindows = windows;
        if (m_windows)
        {
            m_windows->SetWindows(windows);
        }
    }

    bool WebTerminals::Active() const
    {
        return m_server && m_server->Port() != 0;
    }

    bool WebTerminals::ShowQr()
    {
        if (!Active())
        {
            return false;
        }
        const QrMatrix qr = MakeQr(m_qrUrl);
        GtkWidget* window = gtk_window_new();
        gtk_window_set_transient_for(GTK_WINDOW(window), m_app.window ? m_app.window->Gtk() : nullptr);
        gtk_window_set_title(GTK_WINDOW(window), "Terminals in the browser");
        gtk_window_set_resizable(GTK_WINDOW(window), FALSE);

        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
        for (auto setMargin : {gtk_widget_set_margin_start, gtk_widget_set_margin_end, gtk_widget_set_margin_top, gtk_widget_set_margin_bottom})
        {
            setMargin(box, 20);
        }
        GtkWidget* hint = gtk_label_new("Scan with a phone on the same network.");
        gtk_box_append(GTK_BOX(box), hint);

        // Quiet zone of 4 modules around the code, as the standard asks.
        constexpr int Quiet = 4;
        constexpr int ModulePixels = 8;
        const int cells = qr.size + 2 * Quiet;
        GtkWidget* area = gtk_drawing_area_new();
        gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(area), cells * ModulePixels);
        gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), cells * ModulePixels);
        gtk_widget_set_halign(area, GTK_ALIGN_CENTER);
        auto* matrix = new QrMatrix{qr};
        g_object_set_data_full(G_OBJECT(area), "qr", matrix, [](gpointer data) { delete static_cast<QrMatrix*>(data); });
        gtk_drawing_area_set_draw_func(
            GTK_DRAWING_AREA(area),
            [](GtkDrawingArea*, cairo_t* cr, int width, int height, gpointer data) {
                const auto& code = *static_cast<QrMatrix*>(data);
                // Always black on white, so a phone reads it in either theme.
                cairo_set_source_rgb(cr, 1, 1, 1);
                cairo_paint(cr);
                if (code.size == 0)
                {
                    return;
                }
                const double module = static_cast<double>(std::min(width, height)) / (code.size + 2 * Quiet);
                cairo_set_source_rgb(cr, 0, 0, 0);
                for (int y = 0; y < code.size; ++y)
                {
                    for (int x = 0; x < code.size; ++x)
                    {
                        if (code.At(x, y))
                        {
                            cairo_rectangle(cr, (x + Quiet) * module, (y + Quiet) * module, module + 0.5, module + 0.5);
                        }
                    }
                }
                cairo_fill(cr);
            },
            matrix, nullptr);
        gtk_box_append(GTK_BOX(box), area);

        const std::string text = m_where + "\nPIN " + m_pin;
        GtkWidget* details = gtk_label_new(text.c_str());
        gtk_label_set_selectable(GTK_LABEL(details), TRUE);
        gtk_label_set_justify(GTK_LABEL(details), GTK_JUSTIFY_CENTER);
        gtk_box_append(GTK_BOX(box), details);
        GtkWidget* warning = gtk_label_new("Anyone on the network with the PIN can type as you.");
        gtk_widget_add_css_class(warning, "dim-label");
        gtk_box_append(GTK_BOX(box), warning);
        GtkWidget* close = gtk_button_new_with_mnemonic("_Close");
        g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), window);
        gtk_box_append(GTK_BOX(box), close);

        gtk_window_set_child(GTK_WINDOW(window), box);
        gtk_window_present(GTK_WINDOW(window));
        return true;
    }

    bool WebTerminals::Available() const
    {
        g_autofree char* tmux = g_find_program_in_path("tmux");
        return tmux != nullptr;
    }

    void WebTerminals::Start()
    {
        if (m_app.config.webTerminals)
        {
            Enable(false);
        }
    }

    void WebTerminals::Register(ActionRegistry& actions)
    {
        actions.Add("toggle-web-terminals", [this](const std::string&) { Toggle(); });
        actions.Add("show-web-qr", [this](const std::string&) { ShowQr(); });
    }

    void WebTerminals::Toggle()
    {
        const bool on = !Active();
        if (on ? !Enable(true) : (Disable(), false))
        {
            return;
        }
        m_app.config.webTerminals = on;
        if (!Config::SaveWebTerminals(on))
        {
            std::cerr << "cannot save web-terminals to gibson.conf; it holds until Gibson restarts" << std::endl;
        }
    }

    void WebTerminals::Disable()
    {
        if (m_server)
        {
            m_server->Stop();
        }
        m_server.reset();
        m_windows.reset();
        m_auth.reset();
        // New commands run as before; those already in tmux go on there.
        m_app.commands.SetTmux(false);
        g_autofree char* file = g_build_filename(g_get_user_runtime_dir(), "gibson", "web-terminals.txt", nullptr);
        g_remove(file);
        m_where.clear();
        m_qrUrl.clear();
        m_pin.clear();
        m_app.landscape.SetWebTerminals(false, {});
        if (m_app.sharing)
        {
            m_app.sharing->SetWebPort(0);
        }
        std::cout << "web terminals off" << std::endl;
    }

    bool WebTerminals::Enable(bool announce)
    {
        if (Active())
        {
            return true;
        }
        if (!Available())
        {
            std::cerr << "web terminals: tmux is not installed (sudo dnf install tmux)" << std::endl;
            if (announce)
            {
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "tmux is needed",
                    "Browser terminals show commands that run in tmux. Install it (sudo dnf install tmux) and try again.", {"OK"}, nullptr,
                    [](int) {});
            }
            return false;
        }
        m_auth = std::make_unique<WebAuth>();
        m_server = std::make_unique<WebServer>(*m_auth);
        m_windows = std::make_unique<WebWindows>();
        m_server->SetWindowFeed(m_windows.get());
        const uint16_t port = m_server->Start(static_cast<uint16_t>(m_app.config.webPort));
        if (port == 0)
        {
            m_server.reset();
            m_windows.reset();
            m_auth.reset();
            return false;
        }
        // From now on commands run in tmux, so there is something to attach to.
        m_app.commands.SetTmux(true);
        // The windows may have been listed already, before this was on.
        m_windows->SetWindows(m_lastWindows);

        std::string where;
        for (const std::string& address : LanAddresses())
        {
            where += (where.empty() ? "" : "  ") + std::string("http://") + address + ":" + std::to_string(port);
        }
        if (where.empty())
        {
            where = "http://" + std::string(g_get_host_name()) + ":" + std::to_string(port);
        }
        const std::string pin = m_auth->PinText();
        m_where = where;
        m_pin = pin;
        // The first address, and the PIN after a # that the page reads and removes.
        m_qrUrl = where.substr(0, where.find(' ')) + "/#" + m_auth->Pin();
        m_app.landscape.SetWebTerminals(true, "Click for the QR code\n" + where);
        if (m_app.sharing)
        {
            m_app.sharing->SetWebPort(port);
        }
        std::cout << "web terminals: open " << where << " and enter the PIN " << pin << std::endl;

        // Kept where only this user can read it, to look up later.
        g_autofree char* folder = g_build_filename(g_get_user_runtime_dir(), "gibson", nullptr);
        g_mkdir_with_parents(folder, 0700);
        g_autofree char* file = g_build_filename(folder, "web-terminals.txt", nullptr);
        {
            std::ofstream out{file, std::ios::trunc};
            out << where << "\nPIN " << pin << "\n";
        }
        chmod(file, 0600);

        const std::string body = where + "\nPIN " + pin;
        if (announce)
        {
            // The one time the PIN is shown on screen after a click; a notification could be missed.
            ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Terminals in the browser",
                "Open this address on a computer or phone on the same network and enter the PIN:\n\n" + body +
                    "\n\nOnly commands started from now on can be seen there. Anyone on the network who learns the PIN can type as you.",
                {"OK"}, nullptr, [](int) {});
        }
        else
        {
            Notify("Terminals in the browser", body, {}, [](bool, uint32_t) {});
        }
        return true;
    }
#endif
}
