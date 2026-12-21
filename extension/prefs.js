// Gibson's Advanced Settings: all of ~/.config/gibson/gibson.conf (settings.js lists
// it), the desktop's switch, and a restart for what is read when Gibson starts.
// Opened from the top bar's menu, or `gnome-extensions prefs gibson@yuripourre.github.com`.

import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk';

import {ExtensionPreferences} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

import {PAGES, SETTINGS, confPath, headlessOnly, readConf, valueOf, writeSetting} from './settings.js';

const SHELL_PATH = '/io/github/yuripourre/Gibson/Shell';
const SHELL_IFACE = 'io.github.yuripourre.Gibson.Shell';

const PAGE_NOTES = {
    desktop: 'The desktop reads these when it starts; the switches also apply at once from the top bar.',
    sharing: 'The Gibson that shares (the desktop, or the service when the desktop is off) reads these when it starts.',
    jobs: 'Read when the Gibson that shares starts. Jobs run as you: turn them on only among computers you trust.',
    models: 'Read when the Gibson that shares starts.',
};

// Asks the Gibson extension in the shell (extension.js) to do something.
function callShell(method, parameters, done) {
    Gio.DBus.session.call('org.gnome.Shell', SHELL_PATH, SHELL_IFACE, method, parameters, null,
        Gio.DBusCallFlags.NONE, -1, null, (connection, result) => {
            let ok = false;
            try {
                connection.call_finish(result);
                ok = true;
            } catch (e) {
                console.error(`Gibson: ${method} failed: ${e.message}`);
            }
            done?.(ok);
        });
}

// Rows read their text as markup.
function esc(text) {
    return GLib.markup_escape_text(text, -1);
}

function rowFor(setting, file, changed) {
    const value = valueOf(file, setting);
    const save = next => {
        if (writeSetting(setting, next))
            changed();
    };
    switch (setting.type) {
    case 'bool': {
        const row = new Adw.SwitchRow({title: esc(setting.title), subtitle: esc(setting.subtitle ?? ''), active: Boolean(value)});
        row.connect('notify::active', () => save(row.active));
        return row;
    }
    case 'int': {
        const row = Adw.SpinRow.new_with_range(setting.min ?? 0, setting.max ?? 1e9, 1);
        row.title = esc(setting.title);
        row.subtitle = esc(setting.subtitle ?? '');
        row.value = Number(value);
        // Saved once it stops changing, not at each step of the arrows.
        let pending = 0;
        row.connect('notify::value', () => {
            if (pending)
                GLib.source_remove(pending);
            pending = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 600, () => {
                pending = 0;
                save(row.value);
                return GLib.SOURCE_REMOVE;
            });
        });
        return row;
    }
    case 'choice': {
        const labels = setting.choices.map(([, label]) => label);
        const index = Math.max(0, setting.choices.findIndex(([choice]) => choice === value));
        const row = new Adw.ComboRow({title: esc(setting.title), subtitle: esc(setting.subtitle ?? ''), model: Gtk.StringList.new(labels), selected: index,});
        row.connect('notify::selected', () => save(setting.choices[row.selected][0]));
        return row;
    }
    default: {
        // Applied with its button (or Enter), so a half-typed value is never saved.
        const row = new Adw.EntryRow({title: esc(setting.title), text: String(value ?? ''), show_apply_button: true});
        if (setting.subtitle)
            row.tooltip_text = setting.subtitle;
        row.connect('apply', () => save(row.text.trim()));
        return row;
    }
    }
}

export default class GibsonPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        window.set_default_size(720, 780);
        window.search_enabled = true;
        const file = readConf();

        let restartRow = null;
        const changed = () => {
            if (restartRow)
                restartRow.subtitle = 'Changed: restart Gibson for it to read them';
        };

        const home = new Adw.PreferencesPage({title: 'Gibson', icon_name: 'emblem-system-symbolic'});
        const gibson = new Adw.PreferencesGroup({
            title: 'Gibson',
            description: 'With the desktop off, Gibson keeps running as the service: it is found and paired by the other computers, runs their jobs and takes their updates.',
        });
        const desktop = new Adw.SwitchRow({
            title: 'Gibson Desktop',
            subtitle: 'The 3D desktop. Off: headless only, as Run Headless Only on the floor',
            active: !headlessOnly(file),
        });
        desktop.connect('notify::active', () => callShell('SetDesktop', new GLib.Variant('(b)', [desktop.active])));
        gibson.add(desktop);
        restartRow = new Adw.ActionRow({title: 'Restart Gibson', subtitle: 'Most settings are read when Gibson starts'});
        const restart = new Gtk.Button({label: 'Restart', valign: Gtk.Align.CENTER});
        restart.connect('clicked', () => callShell('RestartGibson', null, ok => {
            restartRow.subtitle = ok ? 'Restarted: Gibson reads its settings again' : 'Could not reach the Gibson extension';
        }));
        restartRow.add_suffix(restart);
        gibson.add(restartRow);
        const fileRow = new Adw.ActionRow({title: 'Settings file', subtitle: esc(confPath())});
        const open = new Gtk.Button({icon_name: 'document-open-symbolic', valign: Gtk.Align.CENTER, tooltip_text: 'Open gibson.conf'});
        open.connect('clicked', () => {
            try {
                Gio.AppInfo.launch_default_for_uri(GLib.filename_to_uri(confPath(), null), null);
            } catch (e) {
                console.error(`Gibson: cannot open gibson.conf: ${e.message}`);
            }
        });
        fileRow.add_suffix(open);
        gibson.add(fileRow);
        home.add(gibson);
        window.add(home);

        for (const page of PAGES) {
            const settings = SETTINGS.filter(setting => setting.page === page.id);
            if (settings.length === 0)
                continue;
            const view = new Adw.PreferencesPage({title: page.title, icon_name: page.icon});
            const groups = new Map();
            for (const setting of settings) {
                let group = groups.get(setting.group);
                if (!group) {
                    group = new Adw.PreferencesGroup({title: setting.group, description: groups.size === 0 ? PAGE_NOTES[page.id] ?? '' : ''});
                    groups.set(setting.group, group);
                    view.add(group);
                }
                group.add(rowFor(setting, file, changed));
            }
            window.add(view);
        }
    }
}
