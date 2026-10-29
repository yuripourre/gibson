// Runs Gibson as the desktop on GNOME Wayland.
//
// Only a client that mutter itself spawned (Meta.WaylandClient) can have its
// window turned into the desktop, so the extension launches Gibson, pins its
// window below everything on all workspaces, restarts it if it exits, and
// pauses it while it can't be seen (a maximized/fullscreen window covers the
// primary monitor, or the screen is locked).

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

const APP_ID = 'io.github.yuripourre.Gibson';
const OBJECT_PATH = '/io/github/yuripourre/Gibson';
const MIN_RESTART_DELAY = 1;
const MAX_RESTART_DELAY = 30;
// A run this long counts as healthy and resets the restart backoff.
const HEALTHY_RUN_SECONDS = 60;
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
        this._paused = null;
        this._checkId = 0;
        this._restartId = 0;
        this._restartDelay = MIN_RESTART_DELAY;
        this._windows = new Map();
        this._desktopWindow = null;
        this._shownWindow = null;

        this._displaySignals = [
            global.display.connect('window-created', (_display, window) => this._onWindowCreated(window)),
            global.display.connect('notify::focus-window', () => this._scheduleCheck()),
        ];
        this._workspaceSignal = global.workspace_manager.connect('active-workspace-changed',
            () => this._scheduleCheck());
        this._monitorsSignal = Main.layoutManager.connect('monitors-changed', () => this._fitDesktop());
        this._sessionSignal = Main.sessionMode.connect('updated', () => this._scheduleCheck());

        for (const actor of global.get_window_actors())
            this._track(actor.meta_window);

        this._launch();
    }

    disable() {
        this._enabled = false;
        for (const id of [this._checkId, this._restartId]) {
            if (id)
                GLib.source_remove(id);
        }
        this._checkId = this._restartId = 0;
        for (const id of this._displaySignals)
            global.display.disconnect(id);
        global.workspace_manager.disconnect(this._workspaceSignal);
        Main.layoutManager.disconnect(this._monitorsSignal);
        Main.sessionMode.disconnect(this._sessionSignal);
        for (const [window, ids] of this._windows) {
            for (const id of ids)
                window.disconnect(id);
        }
        this._windows.clear();
        this._desktopWindow = null;
        this._shownWindow = null;

        this._process?.send_signal(15);
        this._process = null;
        this._client = null;
    }

    // ----- Process -----

    _binary() {
        const local = GLib.build_filenamev([GLib.get_home_dir(), '.local', 'bin', 'gibson']);
        return GLib.file_test(local, GLib.FileTest.IS_EXECUTABLE) ? local : GLib.find_program_in_path('gibson');
    }

    _launch() {
        const binary = this._binary();
        if (!binary) {
            console.error('Gibson: binary not found (run `make install`)');
            return;
        }
        // Route the app's output to the journal under its own name.
        const journal = GLib.find_program_in_path('systemd-cat');
        const argv = journal ? [journal, '-t', 'gibson', binary] : [binary];

        try {
            const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
            this._client = Meta.WaylandClient.new(global.context, launcher);
            this._process = this._client.spawnv(global.display, argv);
        } catch (e) {
            console.error(`Gibson: failed to start: ${e.message}`);
            this._scheduleRestart();
            return;
        }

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
            if (!this._enabled)
                return;
            if ((GLib.get_monotonic_time() - started) / 1e6 > HEALTHY_RUN_SECONDS)
                this._restartDelay = MIN_RESTART_DELAY;
            this._scheduleRestart();
        });
    }

    _scheduleRestart() {
        if (this._restartId || !this._enabled)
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
            // once initialization is over, and size it once it is shown.
            this._desktopWindow = window;
            this._shownWindow = null;
            GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
                this._pin(window);
                return GLib.SOURCE_REMOVE;
            });
            return;
        }
        this._track(window);
        this._scheduleCheck();
    }

    _pin(window) {
        if (!this._enabled || window !== this._desktopWindow || !this._client)
            return;
        this._client.make_desktop(window);
        this._client.hide_from_window_list(window);
        window.stick();
        console.log('Gibson: pinned as the desktop');
        if (window.get_compositor_private()?.visible) {
            this._shownWindow = window;
            this._fitDesktop();
        } else {
            const id = window.connect('shown', () => {
                window.disconnect(id);
                this._shownWindow = window;
                this._fitDesktop();
            });
        }
    }

    _fitDesktop() {
        const window = this._desktopWindow;
        if (!window || window !== this._shownWindow)
            return;
        const rect = global.display.get_monitor_geometry(global.display.get_primary_monitor());
        window.move_resize_frame(false, rect.x, rect.y, rect.width, rect.height);
    }

    // ----- Pausing -----

    _track(window) {
        if (this._windows.has(window) || window.get_window_type() !== Meta.WindowType.NORMAL)
            return;

        const ids = WINDOW_SIGNALS.map(signal => window.connect(signal, () => this._scheduleCheck()));
        ids.push(window.connect('unmanaged', () => {
            for (const id of this._windows.get(window) ?? [])
                window.disconnect(id);
            this._windows.delete(window);
            this._scheduleCheck();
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
