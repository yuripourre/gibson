#include "WebTerminals.h"

#include "Sharing.h"
#include "Window.h"
#include "sharing/ShareNotifier.h"

#ifndef _WIN32
#include "WebCertificate.h"
#include "Qr.h"
#include "parts/PeerText.h"
#include "LocalApi.h"
#include "SftpClient.h"
#include "WebAuth.h"
#include "WebPeers.h"
#include "WebServer.h"
#include "WebSignIn.h"
#include "WebWindows.h"
#include "Wire.h"

#include <glib/gstdio.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <iostream>
#include <vector>
#endif

namespace Gibson
{
#ifdef _WIN32
    // The web package is not built on Windows, and these stay empty here: the
    // destructor only needs the types complete to destroy nothing.
    class WebAuth
    {
    };
    class WebServer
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
    void WebTerminals::RefreshDials(const std::vector<PeerView>&) {}
    void WebTerminals::InstallFileBrowse() {}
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

        // "ab12cd…" as browsers show a certificate's SHA-256: "AB:12:CD:…".
        std::string BrowserFingerprint(const std::string& hex)
        {
            std::string out;
            for (size_t i = 0; i + 1 < hex.size(); i += 2)
            {
                out += (out.empty() ? "" : ":") + std::string{static_cast<char>(g_ascii_toupper(hex[i])), static_cast<char>(g_ascii_toupper(hex[i + 1]))};
            }
            return out;
        }

        // The two halves of a fingerprint on two lines, so a dialog stays narrow.
        std::string FingerprintLines(const std::string& fingerprint)
        {
            const size_t half = fingerprint.size() / 2;
            const size_t cut = fingerprint.find(':', half);
            return cut == std::string::npos ? fingerprint : fingerprint.substr(0, cut + 1) + "\n" + fingerprint.substr(cut + 1);
        }

        WebPeerJob JobFrom(const PeerGenJob& job)
        {
            WebPeerJob item;
            item.id = job.id;
            item.label = job.label;
            item.running = job.running;
            item.progress = job.progress;
            item.message = job.message;
            item.elapsed = job.elapsed;
            item.worker = job.worker;
            item.gpu = job.gpu;
            item.lines = job.lines;
            return item;
        }

        std::vector<WebPeerInfo> BoardFrom(const std::vector<PeerView>& views)
        {
            std::vector<WebPeerInfo> board;
            for (const PeerView& peer : views)
            {
                if (!peer.self && !peer.paired)
                {
                    continue;
                }
                WebPeerInfo info;
                info.fingerprint = peer.fingerprint;
                info.name = peer.name;
                info.state = PeerStateText(peer);
                info.self = peer.self;
                info.statsKnown = peer.stats.known;
                if (peer.stats.known)
                {
                    info.cpuPercent = peer.stats.cpuPercent;
                    info.cores = peer.stats.cores;
                    info.memUsed = peer.stats.memUsed;
                    info.memTotal = peer.stats.memTotal;
                    for (const VideoMemory& gpu : peer.stats.gpus)
                    {
                        info.gpus.push_back({gpu.name, gpu.used, gpu.total, gpu.shared});
                    }
                    for (const PeerDisk& disk : peer.stats.disks)
                    {
                        info.disks.push_back({disk.name, disk.used, disk.total});
                    }
                }
                info.jobsLimit = peer.gen.limit;
                info.gpuSlots = peer.gen.gpuSlots;
                for (const PeerGenJob* job : RunningGenJobs(peer))
                {
                    info.jobs.push_back(JobFrom(*job));
                }
                for (const PeerQueuedJob& waiting : peer.gen.line)
                {
                    info.waiting.push_back({waiting.id, waiting.label, waiting.gpu, waiting.core});
                }
                board.push_back(std::move(info));
            }
            return board;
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

    void WebTerminals::SetPeers(const std::vector<PeerView>& peers)
    {
        m_lastPeers = peers;
        RefreshDials(peers);
        if (m_server)
        {
            m_server->SetPeersJson(WebPeersJson(BoardFrom(peers)));
        }
    }

    void WebTerminals::RefreshDials(const std::vector<PeerView>& peers)
    {
        std::map<std::string, PeerDial> dials;
        for (const PeerView& peer : peers)
        {
            if (peer.self || !peer.paired || !Reachable(peer) || peer.address.empty() || peer.port == 0 || !ValidDialAddress(peer.address))
            {
                continue;
            }
            if (!peer.user.empty() && !ValidSshAccount(peer.user))
            {
                continue;
            }
            dials[peer.fingerprint] = PeerDial{peer.address, peer.port, peer.user, peer.name};
        }
        std::lock_guard lock(m_dialsMutex);
        m_dials = std::move(dials);
    }

    void WebTerminals::InstallFileBrowse()
    {
        if (!m_server)
        {
            return;
        }
        m_server->SetFileBrowse(
            [this](const std::string& fingerprint, const std::string& path, std::string& json, std::string& error) {
                PeerDial dial;
                {
                    std::lock_guard lock(m_dialsMutex);
                    const auto it = m_dials.find(fingerprint);
                    if (it == m_dials.end())
                    {
                        error = "not found";
                        return false;
                    }
                    dial = it->second;
                }
                std::vector<SftpEntry> entries;
                if (!SftpList({dial.address, dial.port, dial.user}, path, entries, error))
                {
                    return false;
                }
                std::string normalized;
                std::string pathError;
                if (!NormalizeSftpPath(path, normalized, pathError))
                {
                    error = pathError;
                    return false;
                }
                std::string list;
                for (const SftpEntry& entry : entries)
                {
                    list += (list.empty() ? "" : ",");
                    list += "{\"name\":" + JsonString(entry.name);
                    list += ",\"directory\":" + std::string(entry.directory ? "true" : "false");
                    list += ",\"size\":" + std::to_string(entry.size);
                    list += ",\"mtime\":" + std::to_string(static_cast<long long>(entry.mtime));
                    list += "}";
                }
                json = "{\"path\":" + JsonString(normalized) + ",\"name\":" + JsonString(dial.name) + ",\"entries\":[" + list + "]}";
                return true;
            },
            [this](const std::string& fingerprint, const std::string& path, std::string& bytes, std::string& filename, std::string& error) {
                PeerDial dial;
                {
                    std::lock_guard lock(m_dialsMutex);
                    const auto it = m_dials.find(fingerprint);
                    if (it == m_dials.end())
                    {
                        error = "not found";
                        return false;
                    }
                    dial = it->second;
                }
                if (!SftpRead({dial.address, dial.port, dial.user}, path, bytes, error))
                {
                    return false;
                }
                std::string normalized;
                std::string pathError;
                if (!NormalizeSftpPath(path, normalized, pathError))
                {
                    error = pathError;
                    return false;
                }
                const size_t slash = normalized.rfind('/');
                filename = slash == std::string::npos || slash + 1 >= normalized.size() ? "file" : normalized.substr(slash + 1);
                return true;
            });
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

        const std::string text = m_where + "\nPIN " + m_pin + "\n\nCertificate (SHA-256):\n" + FingerprintLines(m_fingerprint);
        GtkWidget* details = gtk_label_new(text.c_str());
        gtk_label_set_selectable(GTK_LABEL(details), TRUE);
        gtk_label_set_justify(GTK_LABEL(details), GTK_JUSTIFY_CENTER);
        gtk_box_append(GTK_BOX(box), details);
        GtkWidget* warning = gtk_label_new(
            "The browser warns about the certificate the first time: it is this computer's own.\nAccept it only if its SHA-256 "
            "fingerprint matches the one above.\nAnyone on the network with the PIN can type as you and read paired computers' files.");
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
        g_remove(WebSignInPath().c_str());
        m_where.clear();
        m_qrUrl.clear();
        m_pin.clear();
        m_fingerprint.clear();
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
        // The page's own certificate, made once, so a browser that accepted it keeps accepting it
        // after a restart.
        g_autofree char* identityFolder = g_build_filename(g_get_user_data_dir(), "gibson", "web-identity", nullptr);
        WebCertificate identity;
        if (!identity.LoadOrCreate(identityFolder))
        {
            std::cerr << "web terminals: cannot make or read the certificate in " << identityFolder << std::endl;
            return false;
        }
        m_auth = std::make_unique<WebAuth>();
        m_server = std::make_unique<WebServer>(*m_auth);
        m_server->SetCertificate(identity.Certificate());
        m_windows = std::make_unique<WebWindows>();
        m_server->SetWindowFeed(m_windows.get());
        InstallFileBrowse();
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
        // The windows and peers may have been listed already, before this was on.
        m_windows->SetWindows(m_lastWindows);
        RefreshDials(m_lastPeers);
        m_server->SetPeersJson(WebPeersJson(BoardFrom(m_lastPeers)));

        std::string where;
        for (const std::string& address : LanAddresses())
        {
            where += (where.empty() ? "" : "  ") + std::string("https://") + address + ":" + std::to_string(port);
        }
        if (where.empty())
        {
            where = "https://" + std::string(g_get_host_name()) + ":" + std::to_string(port);
        }
        const std::string pin = m_auth->PinText();
        m_where = where;
        m_pin = pin;
        m_fingerprint = BrowserFingerprint(identity.Fingerprint());
        // The first address, and the key after a # that the page reads and removes:
        // unlike the PIN, it still logs in while someone is guessing PINs.
        m_qrUrl = where.substr(0, where.find(' ')) + "/#" + m_auth->Key();
        m_app.landscape.SetWebTerminals(true, "Click for the QR code\n" + where);
        if (m_app.sharing)
        {
            m_app.sharing->SetWebPort(port);
        }
        std::cout << "web terminals: open " << where << " and enter the PIN " << pin << " (certificate SHA-256 " << m_fingerprint << ")"
                  << std::endl;

        // Kept where only this user can read it, to look up later.
        g_autofree char* folder = g_build_filename(g_get_user_runtime_dir(), "gibson", nullptr);
        g_mkdir_with_parents(folder, 0700);
        // With the sign-in link, for the QR code shown without this window (gibson-desktop --web-qr, the top bar).
        const std::string file = WebSignInPath();
        {
            const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            if (fd >= 0)
            {
                const std::string text = WebSignInText({where, pin, m_fingerprint, m_qrUrl});
                const bool written = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
                close(fd);
                if (!written)
                {
                    g_remove(file.c_str());
                }
            }
        }
        chmod(file.c_str(), 0600);

        const std::string body = where + "\nPIN " + pin + "\n\nThe browser will warn about the certificate the first time: it is this computer's "
            "own. Accept it only if its SHA-256 fingerprint is\n" + FingerprintLines(m_fingerprint);
        if (announce)
        {
            // Turned on from the menu: the one time the PIN is shown on screen.
            ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Terminals in the browser",
                "Open this address on a computer or phone on the same network and enter the PIN:\n\n" + body +
                    "\n\nOnly commands started from now on can be seen there. Anyone on the network who learns the PIN can type as you "
                    "and browse files on paired computers (as those logins).",
                {"OK"}, nullptr, [](int) {});
        }
        // At startup nothing is shown: the address and PIN are in the log and the runtime file.
        return true;
    }
#endif
}
