// Gibson's Advanced Settings: all of ~/.config/gibson/gibson.conf (settings.js lists
// it), the desktop's switch, and a restart for what is read when Gibson starts.
// Opened from the top bar's menu, or `gnome-extensions prefs gibson@supergamebuilder.com`.
//
// Laid out as GNOME Settings is: the sections in a sidebar on the left, and over the
// section shown a search that finds a setting in any of them.

import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk';

import {ExtensionPreferences} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

import {
    MAX_RESOURCES, MAX_SLOTS, PAGES, RESOURCE_NOTES, SETTINGS, confPath, headlessOnly, readConf, resourceSlots,
    validResource, valueOf, writeResource, writeSetting,
} from './settings.js';

const SHELL_PATH = '/com/supergamebuilder/Gibson/Shell';
const SHELL_IFACE = 'com.supergamebuilder.Gibson.Shell';

const HOME = {id: 'gibson', title: 'Gibson', icon: 'emblem-system-symbolic'};
const SECTIONS = [HOME, ...PAGES];

const PAGE_NOTES = {
    desktop: 'The desktop reads these when it starts; the switches also apply at once from the top bar.',
    sharing: 'The Gibson service reads these when it starts.',
    jobs: 'Read when the Gibson service starts. Jobs run as you: turn them on only among computers you trust.',
    models: 'Read when the Gibson service starts.',
};

const WORKERS_GROUP = 'Workers';
const WORKERS_NOTE = 'How many jobs of each kind run at once. A job takes a slot of each kind it names ' +
    '(gibson-run --needs gpu); one that names none is a cpu job. A kind not listed is bounded only by Jobs at once; ' +
    '0 refuses its jobs.';
// What a search for the workers finds them by, beside the kinds' own names.
const WORKERS_WORDS = 'workers kinds slots resources needs at once';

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
    return GLib.markup_escape_text(text ?? '', -1);
}

function matches(query, ...texts) {
    return texts.some(text => (text ?? '').toLowerCase().includes(query));
}

// A spin row is saved once it stops changing, not at each step of the arrows.
function debounced(row, save) {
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
    row.connect('destroy', () => {
        if (pending)
            GLib.source_remove(pending);
        pending = 0;
    });
}

function rowFor(setting, file, changed) {
    const value = valueOf(file, setting);
    const save = next => {
        if (writeSetting(setting, next) && setting.applies !== 'live')
            changed();
    };
    switch (setting.type) {
    case 'bool': {
        const row = new Adw.SwitchRow({title: esc(setting.title), subtitle: esc(setting.subtitle), active: Boolean(value)});
        row.connect('notify::active', () => save(row.active));
        return row;
    }
    case 'int': {
        const row = Adw.SpinRow.new_with_range(setting.min ?? 0, setting.max ?? 1e9, 1);
        row.title = esc(setting.title);
        row.subtitle = esc(setting.subtitle);
        row.value = Number(value);
        debounced(row, next => save(next));
        return row;
    }
    case 'choice': {
        const labels = setting.choices.map(([, label]) => label);
        const index = Math.max(0, setting.choices.findIndex(([choice]) => choice === value));
        const row = new Adw.ComboRow({title: esc(setting.title), subtitle: esc(setting.subtitle), model: Gtk.StringList.new(labels), selected: index});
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

function workerNote(name, slots) {
    if (slots === 0)
        return 'Refused here';
    return RESOURCE_NOTES[name] ?? `Jobs that need ${name} (--needs ${name})`;
}

export default class GibsonPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        window.set_default_size(960, 720);
        window.search_enabled = false;
        // GNOME's dialog refuses a window with no page of its own; ours is shown in its place.
        window.add(new Adw.PreferencesPage({title: HOME.title, icon_name: HOME.icon}));

        this._section = HOME.id;
        this._restartNote = '';
        this._restartRow = null;
        this._holder = new Adw.Bin({vexpand: true, hexpand: true});

        this._title = new Adw.WindowTitle({title: HOME.title});
        const contentHeader = new Adw.HeaderBar({title_widget: this._title});
        this._search = new Gtk.SearchEntry({placeholder_text: 'Search settings', hexpand: true});
        this._search.connect('search-changed', () => this._show());
        this._search.connect('stop-search', () => {
            this._search.text = '';
        });
        // Typing anywhere in the window searches, as in GNOME Settings.
        this._search.set_key_capture_widget(window);
        const searchBar = new Adw.Clamp({maximum_size: 640, child: this._search, margin_top: 6, margin_bottom: 6, margin_start: 12, margin_end: 12});
        const content = new Adw.ToolbarView({content: this._holder});
        content.add_top_bar(contentHeader);
        content.add_top_bar(searchBar);

        const list = new Gtk.ListBox({css_classes: ['navigation-sidebar'], selection_mode: Gtk.SelectionMode.SINGLE});
        for (const section of SECTIONS) {
            const box = new Gtk.Box({spacing: 12, margin_top: 6, margin_bottom: 6, margin_start: 6, margin_end: 6});
            box.append(new Gtk.Image({icon_name: section.icon}));
            box.append(new Gtk.Label({label: section.title, xalign: 0, hexpand: true}));
            const row = new Gtk.ListBoxRow({child: box});
            row._section = section.id;
            list.append(row);
        }
        const sidebar = new Adw.ToolbarView({content: new Gtk.ScrolledWindow({child: list, hscrollbar_policy: Gtk.PolicyType.NEVER, vexpand: true})});
        sidebar.add_top_bar(new Adw.HeaderBar({title_widget: new Adw.WindowTitle({title: 'Gibson Settings'})}));

        const split = new Adw.NavigationSplitView({
            sidebar: new Adw.NavigationPage({title: 'Gibson Settings', child: sidebar}),
            content: new Adw.NavigationPage({title: HOME.title, child: content}),
            min_sidebar_width: 200,
            max_sidebar_width: 260,
        });
        list.connect('row-selected', (_list, row) => {
            if (!row)
                return;
            this._section = row._section;
            const section = SECTIONS.find(s => s.id === row._section);
            this._title.title = section.title;
            split.content.title = section.title;
            if (this._search.text !== '')
                this._search.text = '';
            else
                this._show();
            split.show_content = true;
        });
        // Narrow, the sidebar and the section are one page after the other.
        const narrow = new Adw.Breakpoint({condition: Adw.BreakpointCondition.parse('max-width: 640sp')});
        narrow.add_setter(split, 'collapsed', true);
        window.add_breakpoint(narrow);
        window.set_content(split);

        const find = new Gtk.ShortcutController({scope: Gtk.ShortcutScope.GLOBAL});
        find.add_shortcut(new Gtk.Shortcut({
            trigger: Gtk.ShortcutTrigger.parse_string('<Control>f'),
            action: Gtk.CallbackAction.new(() => {
                this._search.grab_focus();
                return true;
            }),
        }));
        window.add_controller(find);

        list.select_row(list.get_row_at_index(0));
    }

    // The section chosen, or with a search what it finds in all of them. Built from the file as it
    // is now, so a value changed elsewhere (the top bar, a search result) shows as it is.
    _show() {
        const query = this._search.text.trim().toLowerCase();
        this._restartRow = null;
        this._holder.child = query === '' ? this._sectionPage(this._section) : this._resultsPage(query);
    }

    _changed() {
        this._restartNote = 'Changed: restart Gibson for it to read them';
        if (this._restartRow)
            this._restartRow.subtitle = this._restartNote;
    }

    _sectionPage(id) {
        const file = readConf();
        const page = new Adw.PreferencesPage();
        if (id === HOME.id) {
            page.add(this._homeGroup(file, null));
            return page;
        }
        const groups = new Map();
        for (const setting of SETTINGS.filter(s => s.page === id)) {
            let group = groups.get(setting.group);
            if (!group) {
                group = new Adw.PreferencesGroup({title: esc(setting.group), description: groups.size === 0 ? esc(PAGE_NOTES[id]) : ''});
                groups.set(setting.group, group);
                page.add(group);
            }
            group.add(rowFor(setting, file, () => this._changed()));
        }
        if (id === 'jobs')
            page.add(this._workersGroup(file, null));
        return page;
    }

    _resultsPage(query) {
        const file = readConf();
        const page = new Adw.PreferencesPage();
        let found = 0;
        const home = this._homeGroup(file, query);
        if (home) {
            page.add(home);
            found++;
        }
        for (const section of PAGES) {
            const settings = SETTINGS.filter(s => s.page === section.id &&
                matches(query, s.title, s.subtitle, s.key, s.group, section.title));
            if (settings.length > 0) {
                const group = new Adw.PreferencesGroup({title: esc(section.title)});
                for (const setting of settings)
                    group.add(rowFor(setting, file, () => this._changed()));
                page.add(group);
                found++;
            }
            if (section.id === 'jobs') {
                const workers = this._workersGroup(file, query);
                if (workers) {
                    page.add(workers);
                    found++;
                }
            }
        }
        if (found === 0) {
            return new Adw.StatusPage({
                icon_name: 'edit-find-symbolic',
                title: 'No settings found',
                description: esc(`Nothing matches “${this._search.text.trim()}”.`),
            });
        }
        return page;
    }

    // The desktop's switch, the restart and the file. With a query, only what it matches (or null).
    _homeGroup(file, query) {
        const items = [
            ['Display as Wallpaper', 'The 3D desktop. Off: Gibson goes on as the service alone (headless only)', () => {
                const row = new Adw.SwitchRow({active: !headlessOnly(file)});
                row.connect('notify::active', () => callShell('SetDesktop', new GLib.Variant('(b)', [row.active])));
                return row;
            }],
            ['Restart Gibson', 'Most settings are read when Gibson starts', () => {
                const row = new Adw.ActionRow();
                const restart = new Gtk.Button({label: 'Restart', valign: Gtk.Align.CENTER});
                restart.connect('clicked', () => callShell('RestartGibson', null, ok => {
                    this._restartNote = ok ? 'Restarted: Gibson reads its settings again' : 'Could not reach the Gibson extension';
                    row.subtitle = esc(this._restartNote);
                }));
                row.add_suffix(restart);
                this._restartRow = row;
                return row;
            }],
            ['Settings file', confPath(), () => {
                const row = new Adw.ActionRow();
                const open = new Gtk.Button({icon_name: 'document-open-symbolic', valign: Gtk.Align.CENTER, tooltip_text: 'Open gibson.conf'});
                open.add_css_class('flat');
                open.connect('clicked', () => {
                    try {
                        Gio.AppInfo.launch_default_for_uri(GLib.filename_to_uri(confPath(), null), null);
                    } catch (e) {
                        console.error(`Gibson: cannot open gibson.conf: ${e.message}`);
                    }
                });
                row.add_suffix(open);
                return row;
            }],
        ];
        const shown = items.filter(([title, subtitle]) => query === null || matches(query, title, subtitle, 'headless'));
        if (shown.length === 0)
            return null;
        const group = new Adw.PreferencesGroup({
            title: HOME.title,
            description: query === null
                ? 'With the desktop off, Gibson keeps running as the service: it is found and paired by the other computers, runs their jobs and takes their updates.'
                : '',
        });
        for (const [title, subtitle, make] of shown) {
            const row = make();
            row.title = esc(title);
            row.subtitle = esc(title === 'Restart Gibson' && this._restartNote ? this._restartNote : subtitle);
            group.add(row);
        }
        return group;
    }

    // [gen-resources]: one row per kind with its slots, and a way to add another. With a query,
    // only the kinds it names, or all of them when it names the workers (or null).
    _workersGroup(file, query) {
        const listed = resourceSlots(file);
        const aboutWorkers = query !== null && matches(query, WORKERS_WORDS);
        const shown = query === null || aboutWorkers ? listed : listed.filter(([name]) => matches(query, name, RESOURCE_NOTES[name]));
        if (query !== null && shown.length === 0 && !aboutWorkers)
            return null;
        const group = new Adw.PreferencesGroup({
            title: query === null ? WORKERS_GROUP : `Jobs: ${WORKERS_GROUP}`,
            description: query === null || aboutWorkers ? esc(WORKERS_NOTE) : '',
        });
        for (const [name, slots] of shown) {
            const row = Adw.SpinRow.new_with_range(0, MAX_SLOTS, 1);
            row.title = esc(name);
            row.subtitle = esc(workerNote(name, slots));
            row.value = slots;
            debounced(row, value => {
                if (writeResource(name, value)) {
                    row.subtitle = esc(workerNote(name, value));
                    this._changed();
                }
            });
            const remove = new Gtk.Button({icon_name: 'user-trash-symbolic', valign: Gtk.Align.CENTER,
                tooltip_text: `Take ${name} out: then only Jobs at once bounds its jobs`});
            remove.add_css_class('flat');
            remove.connect('clicked', () => {
                if (writeResource(name, null)) {
                    this._changed();
                    this._show();
                }
            });
            row.add_suffix(remove);
            group.add(row);
        }
        if (query !== null && !aboutWorkers)
            return group;
        if (listed.length === 0)
            group.add(new Adw.ActionRow({title: 'No kinds listed', subtitle: 'Only Jobs at once bounds the jobs here'}));
        if (listed.length < MAX_RESOURCES) {
            const add = new Adw.EntryRow({title: 'Add a kind: gpu, cpu, or a name of yours', show_apply_button: true});
            add.connect('changed', () => {
                const name = add.text.trim().toLowerCase();
                if (name === '' || validResource(name))
                    add.remove_css_class('error');
                else
                    add.add_css_class('error');
            });
            add.connect('apply', () => {
                const name = add.text.trim().toLowerCase();
                if (!validResource(name) || listed.some(([kind]) => kind === name)) {
                    add.add_css_class('error');
                    return;
                }
                if (writeResource(name, 1)) {
                    this._changed();
                    this._show();
                }
            });
            group.add(add);
        }
        return group;
    }
}
