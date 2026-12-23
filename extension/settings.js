// What ~/.config/gibson/gibson.conf holds, for the top bar's switches and the
// Advanced Settings window: each setting's key, what it is called, its default
// (as src/config/Config.h has it), and who reads it. The file is read and written
// with GKeyFile keeping its comments, as Gibson itself saves it.
//
//   applies  'desktop'  the desktop reads it when it starts
//            'service'  the Gibson service (gibson) reads it when it starts:
//                       sharing, peers, jobs, updates
//            'shell'    the extension applies it as soon as the file changes
//            'live'     the service reads it again while it runs
//   toggle   the desktop's own action for it (its floor menu's toggle), which applies
//            it at once while the desktop runs

import GLib from 'gi://GLib';

export const GROUP = 'gibson';

export const PAGES = [
    {id: 'desktop', title: 'Desktop', icon: 'user-desktop-symbolic'},
    {id: 'sharing', title: 'Sharing', icon: 'network-workgroup-symbolic'},
    {id: 'jobs', title: 'Jobs', icon: 'system-run-symbolic'},
    {id: 'models', title: 'Language Models', icon: 'chat-symbolic'},
];

export const SETTINGS = [
    // Desktop
    {key: 'low-power', title: 'Low power mode', subtitle: 'Figures stay home, no window pictures, the animation beats slower',
        type: 'bool', default: false, page: 'desktop', group: 'Scene', applies: 'desktop', toggle: 'toggle-low-power', topbar: true},
    {key: 'figures-roam', title: 'Figures roam', subtitle: 'Services and workers wander the scene',
        type: 'bool', default: true, page: 'desktop', group: 'Scene', applies: 'desktop', toggle: 'toggle-figure-roaming', topbar: true},
    {key: 'window-previews', title: 'Window pictures', subtitle: 'Live pictures of the open windows above their buildings',
        type: 'bool', default: true, page: 'desktop', group: 'Scene', applies: 'desktop', toggle: 'toggle-window-previews', topbar: true},
    {key: 'telemetry', title: 'Live sky and telemetry', subtitle: 'The sky, obelisk, river and wall follow the computer',
        type: 'bool', default: true, page: 'desktop', group: 'Scene', applies: 'desktop'},
    {key: 'stocks', title: 'Stocks', subtitle: 'S&P 500 and MSFT as mountains past the river',
        type: 'bool', default: false, page: 'desktop', group: 'Scene', applies: 'desktop', toggle: 'toggle-stocks', topbar: true},
    {key: 'stocks-range', title: 'Stocks range', type: 'choice', default: '1d',
        choices: [['1d', '1 day'], ['3d', '3 days'], ['7d', '7 days']], page: 'desktop', group: 'Scene', applies: 'desktop'},
    {key: 'stocks-pace', title: 'Stocks refresh', type: 'choice', default: '1h',
        choices: [['1h', 'Every hour'], ['1m', 'Every minute'], ['5s', 'Every 5 seconds']], page: 'desktop', group: 'Scene', applies: 'desktop'},
    {key: 'scan-devices', title: 'Network devices', subtitle: 'The devices on the local network, on the near bank',
        type: 'bool', default: false, page: 'desktop', group: 'Network', applies: 'desktop', toggle: 'toggle-network-devices', topbar: true},
    {key: 'scan-wifi', title: 'Wi-Fi networks', subtitle: 'The Wi-Fi networks in range, at the water edge',
        type: 'bool', default: false, page: 'desktop', group: 'Network', applies: 'desktop', toggle: 'toggle-wifi', topbar: true},
    {key: 'root', title: 'Starting folder', subtitle: 'Seeds the world on first run',
        type: 'string', default: '', page: 'desktop', group: 'Files', applies: 'desktop'},
    {key: 'show-hidden', title: 'Show hidden files', type: 'bool', default: false, page: 'desktop', group: 'Files', applies: 'desktop'},
    {key: 'max-items', title: 'Most items in a folder', type: 'int', default: 2000, min: 1, max: 100000, page: 'desktop', group: 'Files', applies: 'desktop'},
    {key: 'terminal', title: 'Terminal', subtitle: 'What runs command objects (empty: found by Gibson)',
        type: 'string', default: '', page: 'desktop', group: 'Files', applies: 'desktop'},
    {key: 'cpu-model', title: 'CPU prism model', subtitle: 'A model file, or the key Gibson saved it as',
        type: 'string', default: '', page: 'desktop', group: 'Files', applies: 'desktop'},

    // Sharing
    {key: 'sharing', title: 'Sharing', subtitle: 'Be found by, and pair with, other Gibsons on the network',
        type: 'bool', default: true, page: 'sharing', group: 'This computer', applies: 'service'},
    {key: 'share', title: 'Shared folder', subtitle: 'The one folder paired computers can browse and send into',
        type: 'string', default: '~/Public', page: 'sharing', group: 'This computer', applies: 'service'},
    {key: 'hosts', title: 'Computers by address', subtitle: 'Beyond the network’s beacons (rented servers), comma-separated',
        type: 'string', default: '', page: 'sharing', group: 'This computer', applies: 'service'},
    {key: 'ssh-port', title: 'ssh port', subtitle: 'Where this computer’s ssh listens, told to the others',
        type: 'int', default: 22, min: 1, max: 65535, page: 'sharing', group: 'This computer', applies: 'service'},
    {key: 'remote-commands', title: 'Remote commands', subtitle: 'Paired computers may run any command here, as you',
        type: 'bool', default: false, page: 'sharing', group: 'What paired computers may do', applies: 'service', toggle: 'toggle-remote-commands', topbar: true},
    {key: 'updates', title: 'Updates from paired computers', type: 'choice', default: 'ask',
        choices: [['ask', 'Ask first'], ['auto', 'Build without asking'], ['off', 'Refuse']], page: 'sharing', group: 'What paired computers may do', applies: 'service'},
    {key: 'web-terminals', title: 'Browser terminals', subtitle: 'A browser on the network, with the PIN, sees and types into commands',
        type: 'bool', default: false, page: 'sharing', group: 'Browser terminals', applies: 'desktop', toggle: 'toggle-web-terminals', topbar: true},
    {key: 'web-port', title: 'Browser terminals port', type: 'int', default: 47616, min: 1024, max: 65535, page: 'sharing', group: 'Browser terminals', applies: 'desktop'},

    // Jobs
    {key: 'generate', title: 'Generation jobs', subtitle: 'Paired computers may run jobs here, as you',
        type: 'bool', default: false, page: 'jobs', group: 'Jobs', applies: 'service'},
    {key: 'gen-command', title: 'Worker', subtitle: 'What the jobs run: `<worker> caps`, `<worker> run <job>`',
        type: 'string', default: '', page: 'jobs', group: 'Jobs', applies: 'service'},
    {key: 'gen-jobs', title: 'Jobs at once', type: 'int', default: 1, min: 1, max: 64, page: 'jobs', group: 'Jobs', applies: 'service'},
    {key: 'gen-timeout', title: 'Time limit (seconds)', subtitle: 'Before a job is stopped',
        type: 'int', default: 3600, min: 10, max: 604800, page: 'jobs', group: 'Jobs', applies: 'service'},
    {key: 'gen-memory-max', title: 'Memory per job', subtitle: 'auto (all but max(4 GB, 10%)), off, 96G, 512M or 80%: past it, the job alone is killed',
        type: 'string', default: 'auto', page: 'jobs', group: 'Jobs', applies: 'service'},
    {key: 'gen-jobs-kept', title: 'Finished Jobs Kept', subtitle: 'Past this many, the oldest finished job is removed with its files and log',
        type: 'int', default: 100, min: 1, max: 500, page: 'jobs', group: 'Jobs', applies: 'live'},
    {key: 'job-notifications', title: 'Jobs as Notifications', subtitle: 'Each running job, here or on a paired computer, as a notification with a progress bar',
        type: 'bool', default: false, page: 'jobs', group: 'Top bar', applies: 'shell', topbar: true},

    // Language models
    {key: 'llm-serve', title: 'Serve this computer’s models', subtitle: 'Paired computers may use the language model server here',
        type: 'bool', default: false, page: 'models', group: 'Serving', applies: 'service'},
    {key: 'llm-backend', title: 'Model server', subtitle: 'Ollama, llama-server, vLLM…',
        type: 'string', default: 'http://127.0.0.1:11434', page: 'models', group: 'Serving', applies: 'service'},
    {key: 'llm-streams', title: 'Requests at once', type: 'int', default: 4, min: 1, max: 16, page: 'models', group: 'Serving', applies: 'service'},
    {key: 'llm-api', title: 'Local endpoint', subtitle: 'An OpenAI-compatible endpoint on 127.0.0.1 that sends each request to a paired computer',
        type: 'bool', default: false, page: 'models', group: 'Using', applies: 'service'},
    {key: 'llm-api-port', title: 'Endpoint port', type: 'int', default: 47617, min: 1024, max: 65535, page: 'models', group: 'Using', applies: 'service'},
];

export function confPath() {
    return GLib.build_filenamev([GLib.get_user_config_dir(), 'gibson', 'gibson.conf']);
}

// The file as it is now (an empty one when there is none, or it cannot be read).
export function readConf() {
    const file = new GLib.KeyFile();
    try {
        file.load_from_file(confPath(), GLib.KeyFileFlags.KEEP_COMMENTS | GLib.KeyFileFlags.KEEP_TRANSLATIONS);
    } catch {
    }
    return file;
}

export function valueOf(file, setting) {
    try {
        switch (setting.type) {
        case 'bool':
            return file.get_boolean(GROUP, setting.key);
        case 'int':
            return file.get_integer(GROUP, setting.key);
        default:
            return file.get_string(GROUP, setting.key);
        }
    } catch {
        return setting.default;
    }
}

// GJS has no GKeyFile.has_key: reading the raw value says it.
export function isSet(file, setting) {
    try {
        file.get_value(GROUP, setting.key);
        return true;
    } catch {
        return false;
    }
}

// Writes one setting, keeping the rest of the file; true when it was saved.
export function writeSetting(setting, value) {
    const folder = GLib.build_filenamev([GLib.get_user_config_dir(), 'gibson']);
    try {
        GLib.mkdir_with_parents(folder, 0o755);
        const file = readConf();
        if (setting.type === 'bool')
            file.set_boolean(GROUP, setting.key, Boolean(value));
        else if (setting.type === 'int')
            file.set_integer(GROUP, setting.key, Math.round(Number(value)));
        else
            file.set_string(GROUP, setting.key, String(value));
        file.save_to_file(confPath());
        return true;
    } catch (e) {
        console.error(`Gibson: cannot write ${setting.key} to gibson.conf: ${e.message}`);
        return false;
    }
}

// [gen-resources]: how many jobs of each kind run at once (GenSlots.h holds the same bounds).
export const RESOURCES = 'gen-resources';
export const MAX_RESOURCES = 16;
export const MAX_SLOTS = 64;
const MAX_RESOURCE_NAME = 32;

// What the kinds most often are, said in the window; any other name is the user's own.
export const RESOURCE_NOTES = {
    cpu: 'Jobs that name no kind, and CPU-heavy ones',
    gpu: 'Jobs that need the GPU (--needs gpu)',
};

export function validResource(name) {
    return name.length > 0 && name.length <= MAX_RESOURCE_NAME && /^[a-z0-9][a-z0-9._-]*$/.test(name);
}

// The kinds listed, in the file's order, with their slots.
export function resourceSlots(file = readConf()) {
    let keys = [];
    try {
        [keys] = file.get_keys(RESOURCES);
    } catch {
        return [];
    }
    const listed = [];
    for (const key of keys) {
        try {
            const slots = file.get_integer(RESOURCES, key);
            if (validResource(key) && slots >= 0)
                listed.push([key, Math.min(slots, MAX_SLOTS)]);
        } catch {
        }
    }
    return listed.slice(0, MAX_RESOURCES);
}

// Sets a kind's slots, or with null takes it out (then only gen-jobs bounds it); true when saved.
export function writeResource(name, slots) {
    if (!validResource(name))
        return false;
    try {
        GLib.mkdir_with_parents(GLib.build_filenamev([GLib.get_user_config_dir(), 'gibson']), 0o755);
        const file = readConf();
        if (slots === null) {
            try {
                file.remove_key(RESOURCES, name);
            } catch {
                // Not there: nothing to take out.
            }
        } else {
            file.set_integer(RESOURCES, name, Math.max(0, Math.min(MAX_SLOTS, Math.round(Number(slots)))));
        }
        file.save_to_file(confPath());
        return true;
    } catch (e) {
        console.error(`Gibson: cannot write [${RESOURCES}] ${name} to gibson.conf: ${e.message}`);
        return false;
    }
}

export function settingByKey(key) {
    return SETTINGS.find(setting => setting.key === key);
}

// Whether the desktop is off: Gibson is only the service (headless-only).
export function headlessOnly(file = readConf()) {
    try {
        return file.get_boolean(GROUP, 'headless-only');
    } catch {
        return false;
    }
}
