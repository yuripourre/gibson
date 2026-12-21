// Runs Gibson as the desktop on GNOME Wayland.
//
// Only a client that mutter itself spawned (Meta.WaylandClient) can have its
// window turned into the desktop, so the extension launches Gibson, pins its
// window below everything on all workspaces, restarts it if it exits, and
// pauses it while it can't be seen (a maximized/fullscreen window covers the
// primary monitor, or the screen is locked).
//
// Its icon on the top bar holds Gibson's switches, as the accessibility menu
// does: the desktop itself (off, Gibson keeps sharing as the service: headless
// only, as the floor menu's Run Headless Only), the floor menu's toggles, and
// Advanced Settings (prefs.js) for the rest of gibson.conf.
//
// It also stands in for the wallpaper: the overview's workspaces show a live
// clone of Gibson instead of the wallpaper, and until Gibson's first frame (at
// login, or while it restarts) a plain cover in its background color hides
// the wallpaper so it never flashes. Gibson asks it, over D-Bus, to hide all
// windows when its floor is clicked.

import Clutter from 'gi://Clutter';
import Cogl from 'gi://Cogl';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as MessageTray from 'resource:///org/gnome/shell/ui/messageTray.js';
import * as ModalDialog from 'resource:///org/gnome/shell/ui/modalDialog.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import {WorkspaceBackground} from 'resource:///org/gnome/shell/ui/workspace.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

import {SETTINGS, confPath, headlessOnly, readConf, valueOf, writeSetting} from './settings.js';

const APP_ID = 'com.supergamebuilder.Gibson.Desktop';
const OBJECT_PATH = '/com/supergamebuilder/Gibson/Desktop';
const MIN_RESTART_DELAY = 1;
const MAX_RESTART_DELAY = 30;
// The service's program (its `jobs --tsv`) and its unit.
const SERVICE_BINARY = 'gibson';
const SERVICE_UNIT = 'gibson.service';
// How many jobs the top bar lists; the rest are counted.
const MAX_JOBS_SHOWN = 12;
const QR_PIXELS = 300;
// A run this long counts as healthy and resets the restart backoff.
const HEALTHY_RUN_SECONDS = 60;
// Exported on the shell's own bus connection, so Gibson reaches it at
// org.gnome.Shell with this path.
const SHELL_PATH = '/com/supergamebuilder/Gibson/Shell';
const SHELL_IFACE = `
<node>
  <interface name="com.supergamebuilder.Gibson.Shell">
    <method name="ShowDesktop"/>
    <method name="ListWindows">
      <arg type="a(tssbb)" name="windows" direction="out"/>
    </method>
    <method name="FocusWindow">
      <arg type="t" name="id" direction="in"/>
    </method>
    <method name="FocusApp">
      <arg type="s" name="appId" direction="in"/>
    </method>
    <method name="Notify">
      <arg type="s" name="title" direction="in"/>
      <arg type="s" name="body" direction="in"/>
      <arg type="as" name="actions" direction="in"/>
      <arg type="u" name="id" direction="out"/>
    </method>
    <method name="UpdateNotification">
      <arg type="u" name="id" direction="in"/>
      <arg type="s" name="title" direction="in"/>
      <arg type="s" name="body" direction="in"/>
      <arg type="b" name="updated" direction="out"/>
    </method>
    <method name="SetHeadlessOnly">
      <arg type="b" name="on" direction="in"/>
    </method>
    <method name="SetDesktop">
      <arg type="b" name="on" direction="in"/>
    </method>
    <method name="RestartGibson"/>
    <signal name="WindowsChanged"/>
    <signal name="NotificationAction">
      <arg type="u" name="id"/>
      <arg type="s" name="action"/>
    </signal>
  </interface>
</node>`;
// Gibson's background colors (src/Theme.h), for the cover.
const DARK_BACKGROUND = '#1c1d20';
const LIGHT_BACKGROUND = '#f2efe9';
// Past this restart delay Gibson is crash-looping; let the wallpaper show.
const COVER_MAX_RESTART_DELAY = 4;
const WINDOW_SIGNALS = [
    'notify::maximized-horizontally',
    'notify::maximized-vertically',
    'notify::fullscreen',
    'notify::minimized',
    'workspace-changed',
    'position-changed',
];

export default class GibsonExtension extends Extension {
    enable() {
        this._enabled = true;
        this._headlessOnly = this._readHeadlessOnly();
        this._paused = null;
        this._checkId = 0;
        this._restartId = 0;
        this._windowsChangedId = 0;
        this._restartDelay = MIN_RESTART_DELAY;
        this._windows = new Map();
        this._desktopWindow = null;
        this._shownWindow = null;

        this._displaySignals = [
            global.display.connect('window-created', (_display, window) => this._onWindowCreated(window)),
            global.display.connect('notify::focus-window', () => {
                this._scheduleCheck();
                this._scheduleWindowsChanged();
            }),
        ];
        this._workspaceSignal = global.workspace_manager.connect('active-workspace-changed',
            () => this._scheduleCheck());
        // Closing the lid without an external screen leaves no monitors for a
        // moment; moving a window then crashes mutter (and the whole session).
        // Wait for the monitor rebuild to finish before refitting.
        this._monitorsSignal = Main.layoutManager.connect('monitors-changed', () => {
            this._fitCover();
            if (this._fitIdle)
                return;
            this._fitIdle = GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
                this._fitIdle = 0;
                this._fitDesktop();
                return GLib.SOURCE_REMOVE;
            });
        });
        this._sessionSignal = Main.sessionMode.connect('updated', () => this._scheduleCheck());

        for (const actor of global.get_window_actors())
            this._track(actor.meta_window);

        this._interfaceSettings = new Gio.Settings({schema_id: 'org.gnome.desktop.interface'});
        this._schemeSignal = this._interfaceSettings.connect('changed::color-scheme', () => this._updateCovers());
        this._cover = new Clutter.Actor({reactive: false});
        Main.layoutManager._backgroundGroup.add_child(this._cover);
        this._fitCover();

        // Workspace backgrounds exist from startup; new ones appear with new workspaces.
        this._layers = new Map();
        this._overviewSignal = Main.overview.connect('showing', () => this._decorateOverview());
        this._workspaceAddedSignal = global.workspace_manager.connect('workspace-added', () => {
            GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
                this._decorateOverview();
                return GLib.SOURCE_REMOVE;
            });
        });
        this._decorateOverview();

        this._dbus = Gio.DBusExportedObject.wrapJSObject(SHELL_IFACE, {
            ShowDesktop: () => this._showDesktop(),
            ListWindows: () => this._listWindows(),
            FocusWindow: id => this._focusWindow(id),
            FocusApp: appId => this._focusApp(appId),
            Notify: (title, body, actions) => this._notify(title, body, actions),
            UpdateNotification: (id, title, body) => this._updateNotification(id, title, body),
            SetHeadlessOnly: on => this._setHeadlessOnly(on),
            // From Advanced Settings: as the top bar's switch, and a restart to read gibson.conf again.
            SetDesktop: on => this._toggleDesktop(on),
            RestartGibson: () => this._restartGibson(),
        });
        this._dbus.export(Gio.DBus.session, SHELL_PATH);

        this._addIndicator();

        if (!this._headlessOnly)
            this._launch();
    }

    // ----- Top bar -----

    _addIndicator() {
        this._indicator = new PanelMenu.Button(0.0, 'Gibson', false);
        this._icon = new St.Icon({style_class: 'system-status-icon'});
        this._indicator.add_child(this._icon);
        const menu = this._indicator.menu;

        this._desktopSwitch = new PopupMenu.PopupSwitchMenuItem('Gibson Desktop', !this._headlessOnly);
        this._desktopSwitch.connect('toggled', (_item, on) => this._toggleDesktop(on));
        menu.addMenuItem(this._desktopSwitch);
        // Said only while the desktop is off.
        this._stateItem = new PopupMenu.PopupMenuItem('Headless: Gibson goes on without the desktop', {reactive: false});
        menu.addMenuItem(this._stateItem);
        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        // The jobs running here and on the paired computers, asked of the service each time the menu opens.
        this._jobsItem = new PopupMenu.PopupSubMenuMenuItem('Running Jobs', true);
        this._jobsItem.icon.icon_name = 'system-run-symbolic';
        menu.addMenuItem(this._jobsItem);
        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        // The floor menu's toggles.
        this._switches = new Map();
        for (const setting of SETTINGS.filter(item => item.topbar)) {
            const item = new PopupMenu.PopupSwitchMenuItem(setting.title, false);
            item.connect('toggled', (_item, on) => this._toggleSetting(setting, on));
            menu.addMenuItem(item);
            this._switches.set(setting, item);
            if (setting.key === 'web-terminals') {
                // Their sign-in QR code, with no window of the desktop's (gibson-desktop --web-qr).
                this._qrItem = new PopupMenu.PopupMenuItem('Show Browser Terminals QR Code…');
                this._qrItem.connect('activate', () => this._showWebQr());
                menu.addMenuItem(this._qrItem);
            }
        }
        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        menu.addAction('Advanced Settings…', () => this.openPreferences());

        // What the desktop or Advanced Settings change shows here too.
        menu.connect('open-state-changed', (_menu, open) => {
            if (open) {
                this._updateIndicator();
                this._updateJobs();
            }
        });
        try {
            this._confMonitor = Gio.File.new_for_path(confPath()).monitor_file(Gio.FileMonitorFlags.NONE, null);
            this._confSignal = this._confMonitor.connect('changed', () => this._scheduleIndicator());
        } catch (e) {
            console.error(`Gibson: cannot watch gibson.conf: ${e.message}`);
        }
        Main.panel.addToStatusArea(this.uuid, this._indicator);
        this._updateIndicator();
    }

    _removeIndicator() {
        if (this._indicatorIdle)
            GLib.source_remove(this._indicatorIdle);
        this._indicatorIdle = 0;
        if (this._confMonitor) {
            this._confMonitor.disconnect(this._confSignal);
            this._confMonitor.cancel();
        }
        this._confMonitor = null;
        this._indicator?.destroy();
        this._qrDialog?.close();
        this._qrDialog = null;
        this._indicator = this._icon = this._desktopSwitch = this._stateItem = this._jobsItem = this._qrItem = null;
        this._switches = null;
    }

    _scheduleIndicator() {
        if (this._indicatorIdle)
            return;
        this._indicatorIdle = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 200, () => {
            this._indicatorIdle = 0;
            this._updateIndicator();
            return GLib.SOURCE_REMOVE;
        });
    }

    _updateIndicator() {
        if (!this._indicator)
            return;
        const file = readConf();
        this._icon.icon_name = this._headlessOnly ? 'network-server-symbolic' : 'user-desktop-symbolic';
        this._desktopSwitch.setToggleState(!this._headlessOnly);
        this._stateItem.visible = this._headlessOnly;
        for (const [setting, item] of this._switches) {
            item.setToggleState(Boolean(valueOf(file, setting)));
            if (setting.key === 'web-terminals' && this._qrItem)
                this._qrItem.visible = Boolean(valueOf(file, setting)) && !this._headlessOnly;
        }
    }

    // ----- Running jobs -----

    _updateJobs() {
        this._capture([this._serviceBinary(), 'jobs', '--tsv'], (ok, text) => {
            if (!this._jobsItem)
                return;
            const jobs = ok ? text.split('\n').map(line => line.split('\t')).filter(fields => fields.length === 9) : [];
            this._fillJobs(jobs, ok);
        });
    }

    _fillJobs(jobs, ok) {
        const submenu = this._jobsItem.menu;
        submenu.removeAll();
        const running = jobs.filter(fields => fields[2] === 'running').length;
        const waiting = jobs.length - running;
        this._jobsItem.label.text = running > 0 ? `Running Jobs (${running})` : 'Running Jobs';
        if (!ok) {
            submenu.addMenuItem(new PopupMenu.PopupMenuItem('The Gibson service is not answering', {reactive: false}));
            return;
        }
        if (jobs.length === 0) {
            submenu.addMenuItem(new PopupMenu.PopupMenuItem('No jobs here or on the paired computers', {reactive: false}));
            return;
        }
        for (const [computer, where, state, label, progress, seconds, worker, message] of jobs.slice(0, MAX_JOBS_SHOWN)) {
            const parts = [where === 'here' ? `${computer} (here)` : computer];
            if (state === 'waiting') {
                parts.push('waiting');
            } else {
                if (progress !== '-')
                    parts.push(`${progress}%`);
                parts.push(this._duration(Number(seconds)));
                if (worker)
                    parts.push(worker);
            }
            const item = new PopupMenu.PopupMenuItem(`${label || 'A job'} — ${parts.join(' · ')}`, {reactive: false});
            if (message)
                item.label.text += `\n${message}`;
            submenu.addMenuItem(item);
        }
        if (jobs.length > MAX_JOBS_SHOWN)
            submenu.addMenuItem(new PopupMenu.PopupMenuItem(`and ${jobs.length - MAX_JOBS_SHOWN} more (${SERVICE_BINARY} jobs)`, {reactive: false}));
        else if (waiting > 0 && running === 0)
            this._jobsItem.label.text = `Running Jobs (${waiting} waiting)`;
    }

    _duration(seconds) {
        if (seconds < 60)
            return `${seconds} s`;
        if (seconds < 3600)
            return `${Math.floor(seconds / 60)} min`;
        const minutes = Math.floor((seconds % 3600) / 60);
        return `${Math.floor(seconds / 3600)} h${minutes ? ` ${minutes} min` : ''}`;
    }

    // ----- Browser terminals' QR code -----

    _showWebQr() {
        const folder = GLib.build_filenamev([GLib.get_user_runtime_dir(), 'gibson']);
        const png = GLib.build_filenamev([folder, 'web-qr.png']);
        this._capture([this._binary(), `--web-qr=${png}`], (ok, _text, errorText) => {
            if (!ok) {
                this._notify('Gibson', errorText.trim() || 'The browser terminals have no QR code now.', []);
                return;
            }
            let where = '';
            let pin = '';
            try {
                const [, bytes] = GLib.file_get_contents(GLib.build_filenamev([folder, 'web-terminals.txt']));
                const lines = new TextDecoder().decode(bytes).split('\n');
                where = lines[0] ?? '';
                pin = (lines.find(line => line.startsWith('PIN ')) ?? '').slice(4);
            } catch {
            }
            this._openQrDialog(png, where, pin);
        });
    }

    _openQrDialog(png, where, pin) {
        this._qrDialog?.close();
        const dialog = new ModalDialog.ModalDialog({destroyOnClose: true});
        const box = new St.BoxLayout({orientation: Clutter.Orientation.VERTICAL, x_align: Clutter.ActorAlign.CENTER, style: 'spacing: 12px; padding: 12px;'});
        box.add_child(new St.Label({text: 'Terminals in the browser', style_class: 'modal-dialog-title', x_align: Clutter.ActorAlign.CENTER}));
        box.add_child(new St.Label({text: 'Scan with a phone on the same network.', x_align: Clutter.ActorAlign.CENTER}));
        box.add_child(new St.Icon({gicon: Gio.FileIcon.new(Gio.File.new_for_path(png)), icon_size: QR_PIXELS, x_align: Clutter.ActorAlign.CENTER}));
        if (where) {
            const words = new St.Label({text: `Or open ${where}\nand enter the PIN ${pin}`, x_align: Clutter.ActorAlign.CENTER});
            words.clutter_text.line_wrap = true;
            box.add_child(words);
        }
        dialog.contentLayout.add_child(box);
        dialog.addButton({label: 'Close', action: () => dialog.close(), key: Clutter.KEY_Escape, default: true});
        // The picture signs in without the PIN: it goes when the dialog does.
        dialog.connect('closed', () => {
            GLib.unlink(png);
            if (this._qrDialog === dialog)
                this._qrDialog = null;
        });
        this._qrDialog = dialog;
        dialog.open();
    }

    // While the desktop runs it applies the toggle itself (and saves it), as from its
    // floor menu; otherwise it is written to gibson.conf, and the service, when it is
    // the one reading it, starts again to read it.
    _toggleSetting(setting, on) {
        if (this._process && setting.toggle) {
            this._activateDesktop('toggle', GLib.Variant.new_string(setting.toggle), ok => {
                if (!ok && writeSetting(setting, on))
                    this._restartServiceFor(setting);
                this._scheduleIndicator();
            });
            return;
        }
        if (writeSetting(setting, on))
            this._restartServiceFor(setting);
        this._scheduleIndicator();
    }

    // The service shares whether the desktop is shown or not: it reads its settings when it starts.
    _restartServiceFor(setting) {
        if (setting.applies === 'service')
            this._run(['systemctl', '--user', 'try-restart', SERVICE_UNIT], () => {});
    }

    // Gibson reads gibson.conf again: the service starts again, and so does the desktop
    // (the extension brings it back at once).
    _restartGibson() {
        this._run(['systemctl', '--user', 'try-restart', SERVICE_UNIT], () => {});
        if (this._process) {
            this._restartDelay = MIN_RESTART_DELAY;
            this._process.send_signal(15);
        }
    }

    _activateDesktop(action, parameter, done) {
        Gio.DBus.session.call(APP_ID, OBJECT_PATH, 'org.gtk.Actions', 'Activate',
            new GLib.Variant('(sava{sv})', [action, parameter ? [parameter] : [], {}]),
            null, Gio.DBusCallFlags.NO_AUTO_START, -1, null,
            (connection, result) => {
                let ok = false;
                try {
                    connection.call_finish(result);
                    ok = true;
                } catch (e) {
                    console.error(`Gibson: the desktop did not take ${action}: ${e.message}`);
                }
                if (this._enabled)
                    done?.(ok);
            });
    }

    _toggleDesktop(on) {
        if (on === !this._headlessOnly)
            return;
        if (on)
            this._resumeDesktop();
        else
            this._goHeadless();
    }

    // As the desktop's Run Headless Only: `gibson-desktop --headless-only` remembers it in
    // gibson.conf and starts the service; then the desktop is closed, not brought back.
    _goHeadless() {
        const binary = this._binary();
        if (!binary) {
            console.error('Gibson: binary not found (run `make install`)');
            this._updateIndicator();
            return;
        }
        this._run([binary, '--headless-only'], ok => {
            if (!ok) {
                console.error('Gibson: gibson-desktop --headless-only failed; the desktop stays');
                this._updateIndicator();
                return;
            }
            this._setHeadlessOnly(true);
            this._process?.send_signal(15);
        });
    }

    // As `gibson-desktop --desktop`: headless-only cleared, the service stopped, then it
    // asks this extension (SetHeadlessOnly) to launch the desktop.
    _resumeDesktop() {
        const binary = this._binary();
        if (!binary) {
            console.error('Gibson: binary not found (run `make install`)');
            this._updateIndicator();
            return;
        }
        this._run([binary, '--desktop'], ok => {
            if (!ok)
                console.error('Gibson: gibson-desktop --desktop failed');
            this._updateIndicator();
        });
    }

    // Runs a program and hands back what it printed (out and errors).
    _capture(argv, done) {
        try {
            const process = Gio.Subprocess.new(argv, Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            process.communicate_utf8_async(null, null, (proc, result) => {
                let ok = false;
                let out = '';
                let errors = '';
                try {
                    [, out, errors] = proc.communicate_utf8_finish(result);
                    ok = proc.get_successful();
                } catch (e) {
                    errors = e.message;
                }
                if (this._enabled)
                    done(ok, out ?? '', errors ?? '');
            });
        } catch (e) {
            console.error(`Gibson: cannot run ${argv[0]}: ${e.message}`);
            done(false, '', e.message);
        }
    }

    _serviceBinary() {
        const local = GLib.build_filenamev([GLib.get_home_dir(), '.local', 'bin', SERVICE_BINARY]);
        return GLib.file_test(local, GLib.FileTest.IS_EXECUTABLE) ? local : SERVICE_BINARY;
    }

    _run(argv, done) {
        try {
            const process = Gio.Subprocess.new(argv, Gio.SubprocessFlags.NONE);
            process.wait_check_async(null, (proc, result) => {
                let ok = false;
                try {
                    ok = proc.wait_check_finish(result);
                } catch {
                }
                if (this._enabled)
                    done(ok);
            });
        } catch (e) {
            console.error(`Gibson: cannot run ${argv[0]}: ${e.message}`);
            done(false);
        }
    }

    // headless-only in ~/.config/gibson/gibson.conf: the desktop stays down.
    _readHeadlessOnly() {
        try {
            const file = new GLib.KeyFile();
            const path = GLib.build_filenamev([GLib.get_user_config_dir(), 'gibson', 'gibson.conf']);
            file.load_from_file(path, GLib.KeyFileFlags.NONE);
            return file.get_boolean('gibson', 'headless-only');
        } catch {
            return false;
        }
    }

    _setHeadlessOnly(on) {
        this._headlessOnly = on;
        this._updateIndicator();
        if (this._restartId) {
            GLib.source_remove(this._restartId);
            this._restartId = 0;
        }
        // A process still exiting relaunches from its wait handler once the flag
        // is clear. Starting another while it is alive would run two.
        if (!on && !this._process)
            this._launch();
        else
            this._updateCovers();
    }

    disable() {
        this._enabled = false;
        for (const id of [this._checkId, this._restartId, this._windowsChangedId, this._fitIdle]) {
            if (id)
                GLib.source_remove(id);
        }
        this._checkId = this._restartId = this._windowsChangedId = this._fitIdle = 0;
        for (const id of this._displaySignals)
            global.display.disconnect(id);
        global.workspace_manager.disconnect(this._workspaceSignal);
        Main.layoutManager.disconnect(this._monitorsSignal);
        Main.sessionMode.disconnect(this._sessionSignal);
        Main.overview.disconnect(this._overviewSignal);
        global.workspace_manager.disconnect(this._workspaceAddedSignal);
        this._interfaceSettings.disconnect(this._schemeSignal);
        this._interfaceSettings = null;
        this._dbus.unexport();
        this._dbus = null;
        this._removeIndicator();
        for (const [background, layer] of this._layers) {
            background.disconnect(layer._gibsonDestroyId);
            layer.destroy();
        }
        this._layers.clear();
        this._cover.destroy();
        this._cover = null;
        for (const [window, ids] of this._windows) {
            for (const id of ids)
                window.disconnect(id);
        }
        this._windows.clear();
        this._desktopWindow = null;
        this._shownWindow = null;

        this._source?.destroy();
        this._source = null;
        this._notifications = null;
        this._process?.send_signal(15);
        this._process = null;
        this._client = null;
    }

    // ----- Process -----

    _binary() {
        const local = GLib.build_filenamev([GLib.get_home_dir(), '.local', 'bin', 'gibson-desktop']);
        return GLib.file_test(local, GLib.FileTest.IS_EXECUTABLE) ? local : GLib.find_program_in_path('gibson-desktop');
    }

    _launch() {
        if (!this._enabled || this._headlessOnly)
            return;
        const binary = this._binary();
        if (!binary) {
            console.error('Gibson: binary not found (run `make install`)');
            this._updateCovers();
            return;
        }
        // Route the app's output to the journal under its own name.
        const journal = GLib.find_program_in_path('systemd-cat');
        const argv = journal ? [journal, '-t', 'gibson-desktop', binary] : [binary];

        try {
            const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
            // GNOME 49+: WaylandClient.new() + spawnv() were removed (mutter MR 4491).
            let launched = false;
            try {
                this._client = Meta.WaylandClient.new_subprocess(global.context, launcher, argv);
                this._process = this._client.get_subprocess();
                launched = true;
            } catch (subErr) {
                if (!subErr.message?.includes('not a function'))
                    throw subErr;
            }
            if (!launched) {
                this._client = Meta.WaylandClient.new(global.context, launcher);
                this._process = this._client.spawnv(global.display, argv);
            }
        } catch (e) {
            console.error(`Gibson: failed to start: ${e.message}`);
            this._process = null;
            this._client = null;
            this._scheduleRestart();
            this._updateCovers();
            return;
        }
        this._updateCovers();

        this._paused = null;
        const started = GLib.get_monotonic_time();
        const process = this._process;
        process.wait_async(null, (proc, result) => {
            try {
                proc.wait_finish(result);
            } catch {
            }
            if (process !== this._process)
                return;
            this._process = null;
            this._client = null;
            this._desktopWindow = null;
            this._shownWindow = null;
            if (!this._enabled || this._headlessOnly) {
                this._updateCovers();
                return;
            }
            if ((GLib.get_monotonic_time() - started) / 1e6 > HEALTHY_RUN_SECONDS)
                this._restartDelay = MIN_RESTART_DELAY;
            this._scheduleRestart();
            this._updateCovers();
        });
    }

    _scheduleRestart() {
        if (this._restartId || !this._enabled || this._headlessOnly)
            return;
        const delay = this._restartDelay;
        this._restartDelay = Math.min(MAX_RESTART_DELAY, this._restartDelay * 2);
        this._restartId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, delay, () => {
            this._restartId = 0;
            this._launch();
            return GLib.SOURCE_REMOVE;
        });
    }

    // ----- Desktop window -----

    _onWindowCreated(window) {
        if (this._client?.owns_window(window)) {
            // `window-created` fires while mutter is still initializing the
            // window (it has no monitor yet); changing its type, workspace or
            // geometry from inside the handler crashes the compositor. Pin it
            // once initialization is over, and size it once it is shown. Only
            // the main window is the desktop: Gibson's dialogs (its forms, its
            // alerts, the QR code) are ordinary windows over it, centered.
            GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
                if (this._isGibsonDialog(window)) {
                    this._centerDialog(window);
                } else {
                    this._desktopWindow = window;
                    this._shownWindow = null;
                    this._pin(window);
                }
                return GLib.SOURCE_REMOVE;
            });
            return;
        }
        this._track(window);
        this._scheduleCheck();
        this._scheduleWindowsChanged();
    }

    _isGibsonDialog(window) {
        if (window.get_transient_for() !== null)
            return true;
        const type = window.get_window_type();
        if (type === Meta.WindowType.DIALOG || type === Meta.WindowType.MODAL_DIALOG)
            return true;
        // A second window while the desktop's own is still there.
        const desktop = this._desktopWindow;
        return desktop !== null && desktop !== window && desktop.get_compositor_private() !== null;
    }

    _centerDialog(window) {
        const place = () => {
            const area = window.get_work_area_current_monitor();
            const frame = window.get_frame_rect();
            window.move_frame(true, area.x + Math.max(0, Math.floor((area.width - frame.width) / 2)),
                area.y + Math.max(0, Math.floor((area.height - frame.height) / 2)));
            Main.activateWindow(window);
        };
        if (window.get_compositor_private()?.visible) {
            place();
            return;
        }
        const id = window.connect('shown', () => {
            window.disconnect(id);
            place();
        });
    }

    _pin(window) {
        if (!this._enabled || window !== this._desktopWindow || !this._client)
            return;
        try {
            window.set_type(Meta.WindowType.DESKTOP);
            window.hide_from_window_list();
        } catch {
            this._client.make_desktop(window);
            this._client.hide_from_window_list(window);
        }
        window.stick();
        console.log('Gibson: pinned as the desktop');
        if (window.get_compositor_private()?.visible) {
            this._shownWindow = window;
            this._fitDesktop();
            this._updateCovers();
        } else {
            const id = window.connect('shown', () => {
                window.disconnect(id);
                this._shownWindow = window;
                this._fitDesktop();
                this._updateCovers();
            });
        }
    }

    _fitDesktop() {
        const window = this._desktopWindow;
        if (!window || window !== this._shownWindow)
            return;
        const primary = global.display.get_primary_monitor();
        if (global.display.get_n_monitors() === 0 || primary < 0)
            return;
        const rect = global.display.get_monitor_geometry(primary);
        window.move_resize_frame(false, rect.x, rect.y, rect.width, rect.height);
    }

    // ----- Standing in for the wallpaper -----

    _backgroundColor() {
        const dark = this._interfaceSettings.get_string('color-scheme') === 'prefer-dark';
        const [, color] = Cogl.Color.from_string(dark ? DARK_BACKGROUND : LIGHT_BACKGROUND);
        return color;
    }

    _fitCover() {
        this._cover?.set_position(0, 0);
        this._cover?.set_size(global.stage.width, global.stage.height);
    }

    // The overview's workspaces each get a layer above their wallpaper: the
    // cover color, with a live clone of Gibson's window once it is shown.
    _decorateOverview() {
        const visit = actor => {
            if (actor instanceof WorkspaceBackground && !this._layers.has(actor)) {
                const layer = new Clutter.Actor({
                    layout_manager: new Clutter.BinLayout(),
                    x_expand: true,
                    y_expand: true,
                });
                layer.add_child(new Clutter.Clone({x_expand: true, y_expand: true}));
                // Above the wallpaper, inside the clipping bin.
                actor._bin.add_child(layer);
                layer._gibsonDestroyId = actor.connect('destroy', () => this._layers.delete(actor));
                this._layers.set(actor, layer);
            }
            for (const child of actor.get_children())
                visit(child);
        };
        visit(Main.layoutManager.overviewGroup);
        this._updateCovers();
    }

    // Covers show while Gibson runs (or is starting); its clone shows once its
    // window is up. Without Gibson, the wallpaper shows as usual.
    _updateCovers() {
        if (!this._enabled)
            return;
        const running = Boolean(this._process) || (Boolean(this._restartId) && this._restartDelay <= COVER_MAX_RESTART_DELAY);
        const actor = this._shownWindow?.get_compositor_private() ?? null;
        const color = this._backgroundColor();
        this._cover.background_color = color;
        this._cover.visible = running;
        for (const layer of this._layers.values()) {
            layer.background_color = color;
            layer.visible = running;
            layer.get_first_child().source = actor;
        }
    }

    // ----- Show desktop -----

    // Minimizes every window on the active workspace, as a click on the
    // wallpaper would on other desktops.
    // The open windows, most recently used first, as Gibson shows them on its
    // app buildings: id, title, the app's desktop id, focused, minimized.
    _listWindows() {
        const tracker = Shell.WindowTracker.get_default();
        return global.display.get_tab_list(Meta.TabList.NORMAL_ALL, null)
            .filter(window => window !== this._desktopWindow)
            .map(window => {
                const appId = tracker.get_window_app(window)?.get_id() ?? '';
                return [window.get_id(), window.get_title() ?? '', appId.replace(/\.desktop$/, ''),
                    window.has_focus(), window.minimized];
            });
    }

    // Raises and focuses one window (unminimizing it, switching workspace if
    // need be); never opens anything.
    _focusWindow(id) {
        const window = global.display.get_tab_list(Meta.TabList.NORMAL_ALL, null).find(w => w.get_id() === id);
        if (!window)
            throw new Error(`No window ${id}`);
        Main.activateWindow(window);
    }

    // Raises a window of that app, or starts it when none is open.
    _focusApp(appId) {
        const id = appId.replace(/\.desktop$/, '');
        const tracker = Shell.WindowTracker.get_default();
        for (const window of global.display.get_tab_list(Meta.TabList.NORMAL_ALL, null)) {
            if (window === this._desktopWindow)
                continue;
            const winApp = tracker.get_window_app(window)?.get_id()?.replace(/\.desktop$/, '') ?? '';
            if (winApp === id) {
                Main.activateWindow(window);
                return;
            }
        }
        const app = Shell.AppSystem.get_default().lookup_app(`${id}.desktop`);
        if (!app)
            throw new Error(`No app ${id}`);
        app.activate();
    }

    // A notification from Gibson, with buttons: `actions` is id, label, id,
    // label... and pressing one tells Gibson (NotificationAction). The text is
    // shown as plain text, since it can come from another computer.
    _notify(title, body, actions) {
        if (!this._source) {
            this._source = new MessageTray.Source({title: 'Gibson', iconName: 'folder-publicshare-symbolic'});
            this._source.connect('destroy', () => {
                this._source = null;
            });
            Main.messageTray.add(this._source);
        }
        this._notificationId = (this._notificationId ?? 0) + 1;
        const id = this._notificationId;
        const notification = new MessageTray.Notification({
            source: this._source,
            title,
            body,
            useBodyMarkup: false,
        });
        for (let i = 0; i + 1 < actions.length; i += 2) {
            const action = actions[i];
            notification.addAction(actions[i + 1], () =>
                this._dbus?.emit_signal('NotificationAction', new GLib.Variant('(us)', [id, action])));
        }
        this._notifications ??= new Map();
        this._notifications.set(id, notification);
        notification.connect('destroy', () => this._notifications?.delete(id));
        this._source.addNotification(notification);
        return id;
    }

    // Changes a notification Gibson showed (a job's progress), in place: false
    // when it is gone (dismissed, or from before a restart).
    _updateNotification(id, title, body) {
        const notification = this._notifications?.get(id);
        if (!notification)
            return false;
        notification.set({title, body});
        return true;
    }

    // Tells Gibson the window list changed, once things settle.
    _scheduleWindowsChanged() {
        if (this._windowsChangedId || !this._dbus)
            return;
        this._windowsChangedId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 150, () => {
            this._windowsChangedId = 0;
            this._dbus?.emit_signal('WindowsChanged', null);
            return GLib.SOURCE_REMOVE;
        });
    }

    _showDesktop() {
        const workspace = global.workspace_manager.get_active_workspace();
        for (const window of workspace.list_windows()) {
            if (window.get_window_type() === Meta.WindowType.NORMAL && !window.minimized &&
                window.can_minimize() && window !== this._desktopWindow)
                window.minimize();
        }
    }

    // ----- Pausing -----

    _track(window) {
        if (this._windows.has(window) || window.get_window_type() !== Meta.WindowType.NORMAL)
            return;

        const ids = WINDOW_SIGNALS.map(signal => window.connect(signal, () => this._scheduleCheck()));
        for (const signal of ['notify::title', 'notify::minimized'])
            ids.push(window.connect(signal, () => this._scheduleWindowsChanged()));
        ids.push(window.connect('unmanaged', () => {
            for (const id of this._windows.get(window) ?? [])
                window.disconnect(id);
            this._windows.delete(window);
            this._scheduleCheck();
            this._scheduleWindowsChanged();
        }));
        this._windows.set(window, ids);
    }

    _scheduleCheck() {
        if (this._checkId)
            return;
        this._checkId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 100, () => {
            this._checkId = 0;
            this._setPaused(Main.sessionMode.isLocked || this._isCovered());
            return GLib.SOURCE_REMOVE;
        });
    }

    _isCovered() {
        const workspace = global.workspace_manager.get_active_workspace();
        const primary = global.display.get_primary_monitor();
        return workspace.list_windows().some(window =>
            window.get_window_type() === Meta.WindowType.NORMAL &&
            !window.minimized &&
            window.get_monitor() === primary &&
            (window.is_fullscreen() || (window.maximized_horizontally && window.maximized_vertically)));
    }

    _setPaused(paused) {
        if (paused === this._paused || !this._process)
            return;
        this._paused = paused;
        Gio.DBus.session.call(APP_ID, OBJECT_PATH, 'org.gtk.Actions', 'Activate',
            new GLib.Variant('(sava{sv})', ['set-paused', [GLib.Variant.new_boolean(paused)], {}]),
            null, Gio.DBusCallFlags.NO_AUTO_START, -1, null,
            (connection, result) => {
                try {
                    connection.call_finish(result);
                } catch {
                    // Not on the bus yet; try again shortly.
                    this._paused = null;
                    this._scheduleCheck();
                }
            });
    }
}
