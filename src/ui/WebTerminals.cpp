#include "WebTerminals.h"

#include "Sharing.h"
#include "Window.h"
#include "sharing/ShareNotifier.h"

#ifndef _WIN32
#include "Qr.h"
#include "WebHost.h"
#include "WebWindows.h"

#include <iostream>
#include <vector>
#endif

namespace Gibson
{
#ifdef _WIN32
    // The web package is not built on Windows, and these stay empty here: the
    // destructor only needs the types complete to destroy nothing.
    class WebHost
    {
    };
    class WebWindows
    {
    };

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
    void WebTerminals::SetPeers(const std::vector<PeerView>&) {}
    bool WebTerminals::Enable(bool) { return false; }
    void WebTerminals::Disable() {}
#else
    namespace
    {
        // The two halves of a fingerprint on two lines, so a dialog stays narrow.
        std::string FingerprintLines(const std::string& fingerprint)
        {
            const size_t half = fingerprint.size() / 2;
            const size_t cut = fingerprint.find(':', half);
            return cut == std::string::npos ? fingerprint : fingerprint.substr(0, cut + 1) + "\n" + fingerprint.substr(cut + 1);
        }
    }

    WebTerminals::WebTerminals(AppContext& app)
        : m_app{app}
    {
    }

    WebTerminals::~WebTerminals()
    {
        m_host.reset();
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

    void WebTerminals::SetPeers(const std::vector<PeerView>& peers)
    {
        m_lastPeers = peers;
        if (m_host)
        {
            m_host->SetPeers(peers);
        }
    }

    bool WebTerminals::Active() const
    {
        return m_host && m_host->Port() != 0;
    }

    bool WebTerminals::ShowQr()
    {
        if (!Active())
        {
            return false;
        }
        const QrMatrix qr = MakeQr(m_host->SignIn().link);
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

        const WebSignIn& signIn = m_host->SignIn();
        const std::string text = signIn.where + "\nPIN " + signIn.pin + "\n\nCertificate (SHA-256):\n" + FingerprintLines(signIn.fingerprint);
        GtkWidget* details = gtk_label_new(text.c_str());
        gtk_label_set_selectable(GTK_LABEL(details), TRUE);
        gtk_label_set_justify(GTK_LABEL(details), GTK_JUSTIFY_CENTER);
        gtk_box_append(GTK_BOX(box), details);
        GtkWidget* warning = gtk_label_new(
            "The browser warns about the certificate the first time: it is this computer's own.\nAccept it only if its SHA-256 "
            "fingerprint matches the one above.\nAnyone on the network with the PIN can read command output and the shared folder's files.");
        gtk_label_set_justify(GTK_LABEL(warning), GTK_JUSTIFY_CENTER);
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
        return WebHost::Available();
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
        if (!on)
        {
            WebHost::Forget();
        }
        m_app.config.webTerminals = on;
        if (!Config::SaveWebTerminals(on))
        {
            std::cerr << "cannot save web-terminals to gibson.conf; it holds until Gibson restarts" << std::endl;
        }
    }

    void WebTerminals::Disable()
    {
        if (m_host)
        {
            m_host->Stop();
        }
        m_host.reset();
        m_windows.reset();
        // New commands run as before; those already in tmux go on there.
        m_app.commands.SetTmux(false);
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
        m_windows = std::make_unique<WebWindows>();
        m_host = std::make_unique<WebHost>();
        m_host->SetPeers(m_lastPeers);
        if (!m_host->Start(static_cast<uint16_t>(m_app.config.webPort), m_app.config.share, m_windows.get()))
        {
            m_host.reset();
            m_windows.reset();
            return false;
        }
        // From now on commands run in tmux, so there is output to read.
        m_app.commands.SetTmux(true);
        // The windows may have been listed already, before this was on.
        m_windows->SetWindows(m_lastWindows);
        const WebSignIn& signIn = m_host->SignIn();
        m_app.landscape.SetWebTerminals(true, "Click for the QR code\n" + signIn.where);
        if (m_app.sharing)
        {
            m_app.sharing->SetWebPort(m_host->Port());
        }

        const std::string body = signIn.where + "\nPIN " + signIn.pin + "\n\nThe browser will warn about the certificate the first time: it is this computer's "
            "own. Accept it only if its SHA-256 fingerprint is\n" + FingerprintLines(signIn.fingerprint);
        if (announce)
        {
            // Turned on from the menu: the one time the PIN is shown on screen.
            ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Terminals in the browser",
                "Open this address on a computer or phone on the same network and enter the PIN:\n\n" + body +
                    "\n\nOnly commands started from now on can be seen there. The page cannot run or type anything, "
                    "but anyone on the network who learns the PIN can read that output and download the files in the shared folder.",
                {"OK"}, nullptr, [](int) {});
        }
        // At startup nothing is shown: the address and PIN are in the log and the runtime file.
        return true;
    }
#endif
}
