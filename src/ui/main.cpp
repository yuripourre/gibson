// Gibson: a 3D file manager that lives on the desktop.
//
//   gibson                 run as the desktop (the GNOME extension launches and pins it;
//                          on Windows gibson-supervisor launches it, and it pins itself)
//   gibson-desktop --windowed      run in a normal window (development)
//   gibson-desktop --root=PATH     show PATH instead of the configured folder
//   gibson-desktop --desktop       leave headless-only and ask the extension to show the desktop again
//   gibson-desktop --headless-only  remember headless-only and start gibson (the extension's top-bar
//                          switch; it closes the desktop itself)
//   gibson-desktop --web-qr[=FILE.png]          the browser terminals' sign-in QR code, in the terminal or as a picture
//   gibson-desktop --web-qr[=FILE.png] --web-qr-host=ADDRESS   the code with that address (Tailscale's)
//   gibson-desktop --web-terminals=on|off       turn the browser terminals on or off (WebCli.h)

#include "App.h"
#include "Config.h"
#include "ShellBridge.h"
#include "WebCli.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <glib-unix.h>
#endif
#include <gtk/gtk.h>

#include <csignal>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
    constexpr const char* DesktopAppId = "com.supergamebuilder.Gibson.Desktop";
    // A separate id lets a development window run next to the desktop instance.
    constexpr const char* WindowedAppId = "com.supergamebuilder.Gibson.Desktop.Devel";

    std::unique_ptr<Gibson::App> g_app;
    Gibson::Options g_options;
    GtkApplication* g_application = nullptr;

    void OnActivate(GtkApplication* application, gpointer)
    {
        if (!g_app)
        {
            g_app = std::make_unique<Gibson::App>(application, g_options);
        }
    }

    void OnShutdown(GApplication*, gpointer)
    {
        g_app.reset();
    }

    template <typename F>
    void WithApp(F&& f)
    {
        if (g_app)
        {
            f(*g_app);
        }
    }

    void OnStartup(GApplication* application, gpointer)
    {
        // Exported on D-Bus through org.gtk.Actions, which is how the GNOME
        // Shell extension pauses Gibson while the desktop is covered.
        static const GActionEntry actions[] = {
            {"set-paused", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.SetPaused(g_variant_get_boolean(p)); }); }, "b", nullptr, nullptr, {}},
            {"reload", +[](GSimpleAction*, GVariant*, gpointer) { WithApp([](auto& app) { app.Reload(); }); }, nullptr, nullptr, nullptr, {}},
            // The top bar's switches: one of the floor menu's toggles (TopBarToggles), saved to gibson.conf as from the menu.
            {"toggle", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.Toggle(g_variant_get_string(p, nullptr)); }); }, "s", nullptr,
                nullptr, {}},
        };
        g_action_map_add_action_entries(G_ACTION_MAP(application), actions, G_N_ELEMENTS(actions), nullptr);

        // Scripting hooks for development: real screenshots and simulated input.
        if (g_options.windowed)
        {
            static const GActionEntry devActions[] = {
                {"capture", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.Capture(g_variant_get_string(p, nullptr)); }); }, "s", nullptr, nullptr, {}},
                {"key", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.SimulateKey(g_variant_get_string(p, nullptr)); }); }, "s", nullptr, nullptr, {}},
                {"hover", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.Hover(g_variant_get_int32(p)); }); }, "i", nullptr, nullptr, {}},
                {"select", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.Select(g_variant_get_int32(p)); }); }, "i", nullptr, nullptr, {}},
                {"activate-entry", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.Activate(g_variant_get_int32(p)); }); }, "i", nullptr, nullptr, {}},
                {"theme", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.ShowTheme(g_variant_get_boolean(p)); }); }, "b", nullptr, nullptr, {}},
                {"view", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.View(g_variant_get_string(p, nullptr)); }); }, "s", nullptr, nullptr, {}},
                {"spin", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.Spin(g_variant_get_double(p)); }); }, "d", nullptr, nullptr, {}},
                {"menu", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.MenuAction(g_variant_get_string(p, nullptr)); }); }, "s", nullptr, nullptr, {}},
                {"open-door", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.OpenDoor(g_variant_get_string(p, nullptr)); }); }, "s", nullptr, nullptr, {}},
                {"world-add", +[](GSimpleAction*, GVariant* p, gpointer) { WithApp([&](auto& app) { app.AddToWorld(g_variant_get_string(p, nullptr)); }); }, "s", nullptr, nullptr, {}},
            };
            g_action_map_add_action_entries(G_ACTION_MAP(application), devActions, G_N_ELEMENTS(devActions), nullptr);
        }
    }

    gboolean OnTerminate(gpointer data)
    {
        g_application_quit(G_APPLICATION(data));
        return G_SOURCE_REMOVE;
    }

    // Gibson is always on, so it should never wake a discrete GPU. When a GPU
    // Mesa drives is present, restrict libglvnd to Mesa (otherwise it loads, and
    // opens devices through, every vendor's driver), and keep GDK off Vulkan
    // entirely: the scene is GL, GTK's GL renderer hands it to the compositor
    // directly, and the Vulkan loader would open every vendor's ICD too.
    // Users can still override any of these variables.
    void PreferIntegratedGpu()
    {
        constexpr const char* MesaVendor = "/usr/share/glvnd/egl_vendor.d/50_mesa.json";
        bool mesaGpu = false;
        if (GDir* dir = g_dir_open("/sys/class/drm", 0, nullptr))
        {
            while (const char* name = g_dir_read_name(dir))
            {
                if (!g_str_has_prefix(name, "renderD"))
                {
                    continue;
                }
                g_autofree char* link = g_strdup_printf("/sys/class/drm/%s/device/driver", name);
                g_autofree char* target = g_file_read_link(link, nullptr);
                g_autofree char* driver = target ? g_path_get_basename(target) : nullptr;
                if (driver && (g_str_equal(driver, "i915") || g_str_equal(driver, "xe") || g_str_equal(driver, "amdgpu")))
                {
                    mesaGpu = true;
                }
            }
            g_dir_close(dir);
        }
        if (mesaGpu && g_file_test(MesaVendor, G_FILE_TEST_EXISTS))
        {
            g_setenv("__EGL_VENDOR_LIBRARY_FILENAMES", MesaVendor, FALSE);
            g_setenv("GSK_RENDERER", "ngl", FALSE);
            g_setenv("GDK_DISABLE", "vulkan", FALSE);
        }
    }
}

#ifndef _WIN32
// Clears headless-only and asks the extension to launch
// the desktop. Does nothing when the desktop was not standing aside. Does not
// open a window: only a client the extension spawned can be the desktop.
int ResumeDesktop()
{
    if (!Gibson::Config::Load().headlessOnly)
    {
        return 0;
    }
    if (!Gibson::Config::SaveHeadlessOnly(false))
    {
        std::cerr << "cannot clear headless-only in gibson.conf" << std::endl;
        return 1;
    }
    // The service goes on: the desktop attaches to it (desk.sock).
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    bool accepted = false;
    Gibson::SetHeadlessOnly(false, [&](bool ok) {
        accepted = ok;
        g_main_loop_quit(loop);
    });
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
    if (!accepted && !Gibson::SetDesktopExtensionEnabled(true))
    {
        std::cerr << "the desktop extension did not answer and could not be turned back on; log out and back in" << std::endl;
        return 1;
    }
    return 0;
}
#endif

#ifndef _WIN32
// Remembers headless-only and starts gibson; the caller (the extension) closes the desktop.
int GoHeadlessOnly()
{
    if (!Gibson::Config::SaveHeadlessOnly(true))
    {
        std::cerr << "cannot save headless-only to gibson.conf" << std::endl;
        return 1;
    }
    std::string why;
    if (!Gibson::HeadlessUserService(true, &why))
    {
        std::cerr << "could not start gibson" << (why.empty() ? std::string() : ": " + why) << std::endl;
        if (!Gibson::Config::SaveHeadlessOnly(false))
        {
            std::cerr << "cannot clear headless-only in gibson.conf" << std::endl;
        }
        return 1;
    }
    return 0;
}
#endif

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--desktop") == 0)
        {
#ifdef _WIN32
            std::cerr << "gibson-desktop --desktop is for the GNOME desktop" << std::endl;
            return 1;
#else
            return ResumeDesktop();
#endif
        }
        if (std::strcmp(argv[i], "--web-qr") == 0 || std::strncmp(argv[i], "--web-qr=", 9) == 0)
        {
            std::string host;
            for (int j = 1; j < argc; ++j)
            {
                if (std::strncmp(argv[j], "--web-qr-host=", 14) == 0)
                {
                    host = argv[j] + 14;
                }
            }
            return Gibson::WebQrCommand(argv[i][8] == '=' ? argv[i] + 9 : "", host);
        }
        if (std::strncmp(argv[i], "--web-terminals=", 16) == 0)
        {
            return Gibson::WebTerminalsCommand(argv[i] + 16);
        }
        if (std::strcmp(argv[i], "--headless-only") == 0)
        {
#ifdef _WIN32
            std::cerr << "gibson-desktop --headless-only is for the GNOME desktop" << std::endl;
            return 1;
#else
            return GoHeadlessOnly();
#endif
        }
    }

    PreferIntegratedGpu();

    std::vector<char*> remaining{argv[0]};
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--windowed") == 0)
        {
            g_options.windowed = true;
        }
        else if (std::strncmp(argv[i], "--root=", 7) == 0)
        {
            g_autofree char* expanded = g_canonicalize_filename(argv[i] + 7, nullptr);
            g_options.root = expanded;
        }
        else
        {
            remaining.push_back(argv[i]);
        }
    }

    GtkApplication* application = gtk_application_new(
        g_options.windowed ? WindowedAppId : DesktopAppId, G_APPLICATION_DEFAULT_FLAGS);
    g_application = application;
    g_signal_connect(application, "startup", G_CALLBACK(OnStartup), nullptr);
    g_signal_connect(application, "activate", G_CALLBACK(OnActivate), nullptr);
    g_signal_connect(application, "shutdown", G_CALLBACK(OnShutdown), nullptr);

#ifdef _WIN32
    if (!g_options.windowed)
    {
        // One desktop per session. The handle lives as long as the process.
        CreateMutexW(nullptr, FALSE, L"Local\\com.supergamebuilder.Gibson.Desktop");
        if (GetLastError() == ERROR_ALREADY_EXISTS)
        {
            std::cerr << "Gibson is already the desktop" << std::endl;
            return 0;
        }
        // gibson-supervisor asks it to quit this way: it has no console to send Ctrl+C to.
        HANDLE quit = CreateEventW(nullptr, FALSE, FALSE, L"Local\\com.supergamebuilder.Gibson.Desktop.Quit");
        HANDLE wait = nullptr;
        if (quit != nullptr)
        {
            RegisterWaitForSingleObject(&wait, quit,
                [](PVOID, BOOLEAN) {
                    if (g_application != nullptr)
                    {
                        g_idle_add(OnTerminate, g_application);
                    }
                },
                nullptr, INFINITE, WT_EXECUTEONLYONCE);
        }
    }
    SetConsoleCtrlHandler(
        [](DWORD) -> BOOL {
            if (g_application != nullptr)
            {
                g_idle_add(OnTerminate, g_application);
            }
            return TRUE;
        },
        TRUE);
#else
    g_unix_signal_add(SIGTERM, OnTerminate, application);
    g_unix_signal_add(SIGINT, OnTerminate, application);
#endif

    const int status = g_application_run(G_APPLICATION(application), static_cast<int>(remaining.size()), remaining.data());
    g_object_unref(application);
    return status;
}
