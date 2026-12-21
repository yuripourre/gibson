#include "WebCli.h"

#include "Config.h"

#ifndef _WIN32
#include "WebServer.h"
#include "WebSignIn.h"
#endif

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>

#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr const char* DesktopAppId = "com.supergamebuilder.Gibson.Desktop";
        constexpr const char* DesktopPath = "/com/supergamebuilder/Gibson/Desktop";
        constexpr const char* ToggleAction = "toggle-web-terminals";
        constexpr int PixelsPerModule = 8;
        constexpr int QuietModules = 4;

#ifndef _WIN32
        bool WritePng(const QrMatrix& qr, const std::string& path, std::string& error)
        {
            const int side = (qr.size + 2 * QuietModules) * PixelsPerModule;
            GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, side, side);
            if (pixbuf == nullptr)
            {
                error = "out of memory";
                return false;
            }
            guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
            const int stride = gdk_pixbuf_get_rowstride(pixbuf);
            for (int y = 0; y < side; ++y)
            {
                for (int x = 0; x < side; ++x)
                {
                    const bool dark = qr.At(x / PixelsPerModule - QuietModules, y / PixelsPerModule - QuietModules);
                    guchar* pixel = pixels + y * stride + x * 3;
                    pixel[0] = pixel[1] = pixel[2] = dark ? 0 : 255;
                }
            }
            g_autoptr(GError) failure = nullptr;
            const bool saved = gdk_pixbuf_save(pixbuf, path.c_str(), "png", &failure, nullptr);
            g_object_unref(pixbuf);
            if (!saved)
            {
                error = failure ? failure->message : "cannot write it";
            }
            return saved;
        }

        // The desktop running now, on the session bus (it exports its actions there).
        GDBusConnection* RunningDesktop()
        {
            GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
            if (bus == nullptr)
            {
                return nullptr;
            }
            g_autoptr(GVariant) owner = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                "NameHasOwner", g_variant_new("(s)", DesktopAppId), G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr);
            gboolean has = FALSE;
            if (owner != nullptr)
            {
                g_variant_get(owner, "(b)", &has);
            }
            if (!has)
            {
                g_object_unref(bus);
                return nullptr;
            }
            return bus;
        }
#endif
    }

    int WebQrCommand(const std::string& png, const std::string& host)
    {
#ifdef _WIN32
        (void)png;
        (void)host;
        std::cerr << "The browser terminals are not on Windows." << std::endl;
        return 1;
#else
        g_autofree char* text = nullptr;
        if (!g_file_get_contents(WebSignInPath().c_str(), &text, nullptr, nullptr))
        {
            std::cerr << "The browser terminals are off here (gibson-desktop --web-terminals=on turns them on)." << std::endl;
            return 1;
        }
        std::optional<WebSignIn> signIn = ParseWebSignIn(text);
        if (!signIn)
        {
            std::cerr << "The browser terminals' file has no sign-in link: restart Gibson's desktop so a newer one writes it." << std::endl;
            return 1;
        }
        if (!host.empty())
        {
            // The server answers only local and VPN addresses (OnLocalNetwork), so a code for any other would not work.
            const std::optional<std::string> link = OnLocalNetwork(host) ? WithWebHost(signIn->link, host) : std::nullopt;
            if (!link)
            {
                std::cerr << host << " is not a local or Tailscale address of this computer." << std::endl;
                return 1;
            }
            signIn->link = *link;
            signIn->where = link->substr(0, link->find("/#"));
        }
        const QrMatrix qr = MakeQr(signIn->link);
        if (qr.size == 0)
        {
            std::cerr << "The sign-in link is too long for a QR code." << std::endl;
            return 1;
        }
        if (!png.empty())
        {
            std::string error;
            if (!WritePng(qr, png, error))
            {
                std::cerr << "cannot write " << png << ": " << error << std::endl;
                return 1;
            }
            return 0;
        }
        std::cout << (host.empty() ? "Scan with a phone on the same network, or open " : "Scan with a phone that reaches this address, or open ") << signIn->where << " and enter the PIN " << signIn->pin << ".\n\n";
        for (const std::string& line : QrTextLines(qr))
        {
            std::cout << line << "\n";
        }
        std::cout << "\nThe browser warns about the certificate the first time: accept it only if its SHA-256 is\n" << signIn->fingerprint << std::endl;
        return 0;
#endif
    }

    int WebTerminalsCommand(const std::string& state)
    {
        if (state != "on" && state != "off")
        {
            std::cerr << "--web-terminals takes on or off." << std::endl;
            return 1;
        }
        const bool on = state == "on";
#ifdef _WIN32
        std::cerr << "The browser terminals are not on Windows." << std::endl;
        return 1;
#else
        if (GDBusConnection* bus = RunningDesktop())
        {
            // The desktop's own toggle: it starts or stops them, saves it, and says the PIN when they come on.
            bool ok = true;
            if (Config::Load().webTerminals != on)
            {
                g_autoptr(GError) error = nullptr;
                GVariant* parameter = g_variant_new_variant(g_variant_new_string(ToggleAction));
                g_autoptr(GVariant) result = g_dbus_connection_call_sync(bus, DesktopAppId, DesktopPath, "org.gtk.Actions", "Activate",
                    g_variant_new("(s@av@a{sv})", "toggle", g_variant_new_array(G_VARIANT_TYPE_VARIANT, &parameter, 1),
                        g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
                    nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &error);
                ok = result != nullptr;
                if (!ok)
                {
                    std::cerr << "the desktop did not take it: " << (error ? error->message : "no answer") << std::endl;
                }
            }
            g_object_unref(bus);
            if (ok)
            {
                std::cout << "Browser terminals " << state << (on ? ": gibson-desktop --web-qr shows the address, the PIN and the QR code." : ".") << std::endl;
            }
            return ok ? 0 : 1;
        }
        if (!Config::SaveWebTerminals(on))
        {
            std::cerr << "cannot save web-terminals to gibson.conf" << std::endl;
            return 1;
        }
        std::cout << "The desktop is not running: the browser terminals are " << state << " from its next start." << std::endl;
        return 0;
#endif
    }
}
