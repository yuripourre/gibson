#include "App.h"

#include "BuiltinFormats.h"
#include "ContextMenu.h"
#include "actions/ActionGroup.h"
#include "FileActions.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "KeyboardInput.h"
#include "Menus.h"
#include "PointerInput.h"
#include "CpuModelActions.h"
#include "Sharing.h"
#include "ShellBridge.h"
#include "Stocks.h"
#include "NetworkFeeds.h"
#include "ShareUri.h"
#include "StocksFeed.h"
#include "Walking.h"

#include <algorithm>
#include "WebTerminals.h"
#include "LiveMarks.h"
#include "Navigator.h"
#include "WorldActions.h"

#ifdef _WIN32
#include "win/DesktopWindow.h"
#endif

#include <cstdio>
#include <iostream>

namespace Gibson
{
    namespace
    {
        // The confirm button of the headless-only alert; the first button cancels.
        constexpr int HeadlessConfirmButton = 1;

        // Where a peer was last heard, else a local interface it told (not a VPN).
        std::string PeerScanAddress(const PeerView& peer)
        {
            if (!peer.address.empty())
            {
                return peer.address;
            }
            for (const PeerLink& link : peer.links)
            {
                if (link.kind != 'v' && !link.address.empty())
                {
                    return link.address;
                }
            }
            return {};
        }
    }

    AppContext::AppContext(Options options)
        : options{std::move(options)}
        , config{Config::Load()}
        , formats{MakeBuiltinFormats()}
        , scene{formats}
        , fs{formats}
        , world{config.world}
        , models{config.models}
        , commands{config.terminal}
        , services{LoadServiceCatalog(ServiceFolders(), HostFiles())}
    {
        landscape.SetServices(&services);
        if (!this->options.root.empty())
        {
            config.root = this->options.root;
        }
    }

    App::App(GtkApplication* application, Options options)
        : m_app{std::move(options)}
        , m_frames{std::make_unique<FrameLoop>(m_app)}
        , m_highlights{std::make_unique<Highlights>(m_app)}
        , m_navigator{std::make_unique<Navigator>(m_app)}
        , m_marks{std::make_unique<LiveMarks>(m_app)}
        , m_files{std::make_unique<FileActions>(m_app)}
        , m_worldActions{std::make_unique<WorldActions>(m_app)}
        , m_pointer{std::make_unique<PointerInput>(m_app)}
        , m_keyboard{std::make_unique<KeyboardInput>(m_app)}
        , m_theme{[this](bool dark) { OnThemeChanged(dark); }}
        , m_pause{m_app, [this]() { m_keyboard->ReleaseKeys(); }, [this]() { OnResumed(); }}
        , m_cpuModel{std::make_unique<CpuModelActions>(m_app)}
        , m_sharing{std::make_unique<Sharing>(m_app)}
        , m_web{std::make_unique<WebTerminals>(m_app)}
        , m_previews{std::make_unique<WindowPreviews>(m_app)}
    {
        m_app.frames = m_frames.get();
        m_app.highlights = m_highlights.get();
        m_app.navigator = m_navigator.get();
        m_app.marks = m_marks.get();
        m_app.files = m_files.get();
        m_app.worldActions = m_worldActions.get();
        m_app.sharing = m_sharing.get();
        m_app.previews = m_previews.get();
        m_app.web = m_web.get();

        m_app.dark = m_theme.IsDark();
        m_app.landscape.SetTheme(m_app.dark);

        PointerInput& pointer = *m_pointer;
        KeyboardInput& keyboard = *m_keyboard;
        Window::Callbacks callbacks;
        callbacks.realize = [this](bool useEs) {
            m_app.renderer.Realize(useEs, m_app.options.windowed);
            m_app.scene.Upload(m_app.renderer);
            m_app.landscape.Upload(m_app.renderer);
            m_app.realized = true;
            m_marks->ForgetLabels();
            m_marks->SyncLandLabels();
            m_marks->SyncLandIcons();
            m_previews->Realized();
            m_previews->Sync();
        };
        callbacks.unrealize = [this]() {
            m_app.realized = false;
            m_app.renderer.Unrealize();
        };
        callbacks.resize = [this](int, int) { m_frames->Invalidate(); };
        callbacks.render = [this](int width, int height) { m_frames->Render(width, height); };
        callbacks.motion = [&pointer](double x, double y) { pointer.OnMotion(x, y); };
        callbacks.leave = [&pointer]() { pointer.OnLeave(); };
        callbacks.click = [&pointer](double x, double y) { pointer.OnClick(x, y); };
        callbacks.doubleClick = [&pointer](double x, double y) { pointer.OnDoubleClick(x, y); };
        callbacks.contextMenu = [&pointer](double x, double y) { pointer.OnContextMenu(x, y); };
        callbacks.back = [this]() { m_navigator->Up(); };
        callbacks.dragBegin = [&pointer](int button, double x, double y) { pointer.OnDragBegin(button, x, y); };
        callbacks.drag = [&pointer](int button, double x, double y, double dx, double dy) { pointer.OnDrag(button, x, y, dx, dy); };
        callbacks.dragEnd = [&pointer](int) { pointer.OnDragEnd(); };
        callbacks.scroll = [&pointer](double steps, bool shift) { pointer.OnScroll(steps, shift); };
        callbacks.key = [&keyboard](guint keyval, GdkModifierType state) { return keyboard.OnKey(keyval, state); };
        callbacks.keyReleased = [&keyboard](guint keyval) { keyboard.OnKeyReleased(keyval); };
        callbacks.focusLost = [&keyboard]() { keyboard.ReleaseKeys(); };
        callbacks.dragOver = [&pointer](double x, double y, const std::vector<std::string>& items) { return pointer.OnDragOver(x, y, items); };
        callbacks.dragLeave = [&pointer]() { pointer.OnDragLeave(); };
        callbacks.drop = [&pointer](double x, double y, const std::vector<std::string>& items) { return pointer.OnDrop(x, y, items); };

        m_app.window = std::make_unique<Window>(application, m_app.options.windowed, std::move(callbacks));
        m_app.window->SetDark(m_app.dark);
#ifdef _WIN32
        // What the GNOME extension's set-paused does on Linux.
        if (WinDesktop* desktop = m_app.window->Desktop())
        {
            desktop->StartCoverWatch([this](bool paused) { SetPaused(paused); });
        }
#endif

        // Menu actions ("scene.open", ...): each feature registers its own.
        m_files->Register(m_actions);
        m_navigator->Register(m_actions);
        m_worldActions->Register(m_actions);
        m_sharing->Register(m_actions);
        m_cpuModel->Register(m_actions);
        // Paired computers show our prism's model, and one that may run commands here can set it.
        m_cpuModel->SetChanged([this](const std::string& key) { m_sharing->SetLocalPrism(key); });
        m_sharing->SetPrismApplier([this](const std::string& key) { return m_cpuModel->Apply(key); });
        RegisterWalkAction(m_actions, m_app);
        m_previews->Register(m_actions);
        m_app.landscape.SetLowPower(m_app.config.lowPower);
        m_app.renderer.SetLowPower(m_app.config.lowPower);
        m_app.landscape.SetFiguresRoam(m_app.config.figuresRoam);
        auto setRoaming = [this](bool on) {
            m_app.config.figuresRoam = on;
            if (!Config::SaveFiguresRoam(on))
            {
                std::cerr << "cannot save figures-roam to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
            m_app.landscape.SetFiguresRoam(on);
            m_app.frames->Ambient();
            m_app.frames->Invalidate();
        };
        m_actions.Add("toggle-figure-roaming", [this, setRoaming](const std::string&) { setRoaming(!m_app.config.figuresRoam); });
        m_actions.Add("toggle-low-power", [this, setRoaming](const std::string&) {
            m_app.config.lowPower = !m_app.config.lowPower;
            if (!Config::SaveLowPower(m_app.config.lowPower))
            {
                std::cerr << "cannot save low-power to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
            m_app.landscape.SetLowPower(m_app.config.lowPower);
            m_app.renderer.SetLowPower(m_app.config.lowPower);
            if (m_app.config.lowPower)
            {
                // The figures go home and the window pictures stop; they can be turned back on one by one.
                if (m_app.config.figuresRoam)
                {
                    setRoaming(false);
                }
                if (m_previews->Shown())
                {
                    m_previews->Toggle();
                }
            }
            // The files come or go with it.
            m_actions.Run("refresh", "");
            m_app.frames->Ambient();
            m_app.frames->Invalidate();
        });
        m_actions.Add("headless-only", [this](const std::string&) {
            ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Close the desktop?",
                "Gibson goes on without it: this computer stays on the network, runs the jobs and takes the updates of the paired ones, and the wallpaper "
                "comes back. Bring the desktop back from Gibson's icon on the top bar, or with: gibson-desktop --desktop",
                {"Cancel", "Close the Desktop"}, nullptr, [this](int chosen) {
                    if (chosen == HeadlessConfirmButton)
                    {
                        GoHeadless();
                    }
                });
        });
        m_devices = std::make_unique<NetworkDevicesFeed>(m_app);
        m_actions.Add("toggle-network-devices", [this](const std::string&) {
            const bool on = !m_app.config.scanDevices;
            m_app.config.scanDevices = on;
            if (!Config::SaveScanDevices(on))
            {
                std::cerr << "cannot save scan-devices to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
            m_devices->SetOn(on);
        });
        m_actions.Add("check-device", [this](const std::string&) { m_devices->Check(m_app.menuUri); });
        m_actions.Add("audit-network", [this](const std::string&) { m_devices->AuditAll(); });
        m_actions.Add("peer-scan", [this](const std::string& uri) {
            const auto ref = ParseShareUri(uri);
            const PeerView* peer = ref && m_sharing ? m_sharing->Directory().Find(ref->fingerprint) : nullptr;
            if (!peer || peer->self)
            {
                return;
            }
            const std::string address = PeerScanAddress(*peer);
            if (address.empty())
            {
                const std::string who = peer->name.empty() ? std::string("this computer") : peer->name;
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Cannot scan " + who,
                    "Gibson has not heard an address for this computer yet.", {"Close"}, nullptr, [](int) {});
                return;
            }
            m_devices->ScanPeer(peer->name, address);
        });
        m_wifi = std::make_unique<WifiFeed>(m_app);
        m_actions.Add("toggle-wifi", [this](const std::string&) {
            const bool on = !m_app.config.scanWifi;
            m_app.config.scanWifi = on;
            if (!Config::SaveScanWifi(on))
            {
                std::cerr << "cannot save scan-wifi to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
            m_wifi->SetOn(on);
        });
        m_stocks = std::make_unique<StocksFeed>(m_app);
        m_actions.Add("toggle-stocks", [this](const std::string&) {
            const bool on = !m_app.config.stocks;
            m_app.config.stocks = on;
            if (!Config::SaveStocks(on))
            {
                std::cerr << "cannot save stocks to gibson.conf; it holds until Gibson restarts" << std::endl;
            }
            m_stocks->SetOn(on);
        });
        m_actions.Add(StockSpanDayAction, [this](const std::string&) { m_stocks->SetSpan(StockSpan::Day); });
        m_actions.Add(StockSpanThreeDaysAction, [this](const std::string&) { m_stocks->SetSpan(StockSpan::ThreeDays); });
        m_actions.Add(StockSpanWeekAction, [this](const std::string&) { m_stocks->SetSpan(StockSpan::Week); });
        m_actions.Add(StockPaceHourAction, [this](const std::string&) { m_stocks->SetPace(StockPace::Hour); });
        m_actions.Add(StockPaceMinuteAction, [this](const std::string&) { m_stocks->SetPace(StockPace::Minute); });
        m_actions.Add(StockPaceFiveSecondsAction, [this](const std::string&) { m_stocks->SetPace(StockPace::FiveSeconds); });
        m_actions.Add(StockRefreshAction, [this](const std::string&) { m_stocks->Refresh(); });
        m_web->Register(m_actions);
        InstallActions(GTK_WIDGET(m_app.window->Gtk()), m_actions, [this]() {
            if (std::string chosen = TakeMenuActionUri(); !chosen.empty())
            {
                return chosen;
            }
            return m_app.menuUri;
        });

        m_app.commands.SetChanged([this](const std::string&) {
            m_marks->UpdateMarks();
            m_marks->CommandTimer();
            const int hovered = m_app.scene.Hovered();
            if (hovered >= 0 && m_app.formats.Runs(m_app.scene.Entries()[hovered]) && !m_highlights->CardPending())
            {
                m_highlights->ShowCard(hovered);
            }
        });
        if (m_app.config.telemetry)
        {
            m_app.monitor.Start([this](const SystemSnapshot& snapshot) {
                m_app.landscape.SetSnapshot(snapshot, m_frames->Clock());
                m_sharing->OnSnapshot(snapshot);
                // A picture can change with nothing else to redraw.
                m_marks->SyncLandIcons();
                m_previews->Sync();
                m_frames->Ambient();
            });
            // The apps' open windows, asked for again whenever they change;
            // while covered nobody sees them, so once on resuming instead.
            m_windows.Start([this]() {
                if (!m_app.paused)
                {
                    RefreshWindows();
                }
            });
            RefreshWindows();
        }

        m_navigator->Start();
        m_cpuModel->Start();
        m_sharing->Start();
        m_web->Start();
        if (m_app.config.stocks)
        {
            m_stocks->SetOn(true);
        }
        // After sharing has started, so the other Gibsons are known and left out.
        m_devices->SetOn(m_app.config.scanDevices);
        m_wifi->SetOn(m_app.config.scanWifi);
    }

    void App::GoHeadless()
    {
        auto tell = [this](const char* title, const char* detail) {
            ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, title, detail, {"Close"}, nullptr, [](int) {});
        };
        if (!Config::SaveHeadlessOnly(true))
        {
            std::cerr << "cannot save headless-only to gibson.conf" << std::endl;
            tell("Could not remember this", "headless-only could not be written to gibson.conf.");
            return;
        }
        m_app.config.headlessOnly = true;
        auto revert = [this]() {
            if (!Config::SaveHeadlessOnly(false))
            {
                std::cerr << "cannot clear headless-only in gibson.conf" << std::endl;
            }
            m_app.config.headlessOnly = false;
        };
        std::string why;
        if (!HeadlessUserService(true, &why))
        {
            revert();
            tell("Could not start headless Gibson", why.empty() ? "The headless program installed beside this one could not be started." : why.c_str());
            return;
        }
        SetHeadlessOnly(true, [this, revert](bool accepted) {
            if (!accepted && !SetDesktopExtensionEnabled(false))
            {
                HeadlessUserService(false);
                revert();
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "The desktop cannot step aside yet",
                    "The Gibson extension would bring the window straight back, and it could not be turned off.", {"Close"}, nullptr, [](int) {});
                return;
            }
            GtkApplication* application = m_app.window ? gtk_window_get_application(m_app.window->Gtk()) : nullptr;
            if (application != nullptr)
            {
                g_application_quit(G_APPLICATION(application));
            }
        });
    }

    App::~App()
    {
        if (m_stocks)
        {
            m_stocks->SetOn(false);
        }
        if (m_devices)
        {
            m_devices->SetOn(false);
        }
        if (m_wifi)
        {
            m_wifi->SetOn(false);
        }
        m_previews.reset();
        m_app.previews = nullptr;
        m_web.reset();
        m_app.web = nullptr;
        m_sharing.reset();
        m_app.sharing = nullptr;
        m_highlights->CancelCard();
        m_frames->Stop();
        m_marks->StopCommandTimer();
        m_app.window.reset();
    }

    void App::Reload()
    {
        m_navigator->Refresh();
    }

    bool App::Toggle(const std::string& action)
    {
        const auto& toggles = TopBarToggles();
        if (std::find(toggles.begin(), toggles.end(), action) == toggles.end())
        {
            return false;
        }
        return m_actions.Run(action, "");
    }

    void App::SetPaused(bool paused)
    {
        m_pause.SetPaused(paused);
    }

    void App::OnThemeChanged(bool dark)
    {
        m_app.dark = dark;
        m_app.window->SetDark(dark);
        m_app.scene.SetTheme(dark);
        m_app.scene.Upload(m_app.renderer);
        m_app.landscape.SetTheme(dark);
        m_frames->Ambient();
        m_frames->Invalidate();
    }

    // ----- Development hooks -----

    void App::Capture(const std::string& path)
    {
        m_frames->Capture(path);
    }

    void App::OnResumed()
    {
        if (m_app.config.telemetry)
        {
            RefreshWindows();
        }
    }

    void App::RefreshWindows()
    {
        ListWindows([this](std::optional<std::vector<OpenWindow>> windows) {
            if (windows)
            {
                m_web->SetWindows(*windows);
                m_app.landscape.SetWindows(std::move(*windows));
                m_marks->SyncLandIcons();
                m_previews->Sync();
                m_frames->Ambient();
            }
        });
    }

    void App::SimulateKey(const std::string& name)
    {
        m_keyboard->SimulateKey(name);
    }

    void App::Hover(int index)
    {
        m_highlights->SetHover(index);
    }

    void App::Select(int index)
    {
        m_highlights->Select(index);
    }

    void App::Activate(int index)
    {
        m_files->Activate(index);
    }

    void App::OpenDoor(const std::string& uri)
    {
        m_sharing->OpenDoor(uri);
    }

    void App::Spin(double pixels)
    {
        m_app.camera.Orbit(static_cast<float>(pixels), 0);
        m_frames->Animate();
    }

    void App::View(const std::string& pose)
    {
        float v[6]{};
        const int n = std::sscanf(pose.c_str(), "%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]);
        if (n < 3)
        {
            return;
        }
        const Vec3 target = n >= 6 ? Vec3{v[3], v[4], v[5]} : m_app.landscape.StationCenter();
        m_app.camera.FlyTo({target, v[0], v[1], v[2]}, 0.01f);
        m_frames->Animate();
    }

    void App::MenuAction(const std::string& action)
    {
        const std::string selected = m_highlights->SelectedUri();
        m_app.menuUri = selected.empty() ? m_navigator->Stack().back().uri : selected;
        m_app.menuPoint.reset();
        gtk_widget_activate_action(GTK_WIDGET(m_app.window->Gtk()), ("scene." + action).c_str(), nullptr);
    }

    void App::AddToWorld(const std::string& spec)
    {
        m_worldActions->AddToWorld(spec);
    }
}
