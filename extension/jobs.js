// The running jobs as regular notifications, one per job, each with a progress
// bar. Asked of the service (`gibson jobs --tsv`) every few seconds.

import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';

import * as BarLevel from 'resource:///org/gnome/shell/ui/barLevel.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {NotificationMessage} from 'resource:///org/gnome/shell/ui/messageList.js';
import * as MessageTray from 'resource:///org/gnome/shell/ui/messageTray.js';
import {InjectionManager} from 'resource:///org/gnome/shell/extensions/extension.js';

const ICON = 'system-run-symbolic';
// Seconds between looks while jobs run, and while none does.
const BUSY_SECONDS = 2;
const IDLE_SECONDS = 5;
// Each job is a source of its own (a source keeps only three notifications).
const MAX_JOBS_SHOWN = 6;

// A notification with a bar: `progress` is 0 to 1, negative when the job has
// said nothing.
const JobNotification = GObject.registerClass({
    Properties: {
        'progress': GObject.ParamSpec.double('progress', null, null,
            GObject.ParamFlags.READWRITE, -1, 1, -1),
    },
}, class GibsonJobNotification extends MessageTray.Notification {
    get progress() {
        return this._progress ?? -1;
    }

    set progress(value) {
        if (this.progress === value)
            return;
        this._progress = value;
        this.notify('progress');
    }
});

// Puts the bar under the text of a job's message, the banner and the one in the
// list alike.
function addBar(message) {
    const {notification} = message;
    if (message._gibsonBar || !(notification instanceof JobNotification))
        return;
    const bar = new BarLevel.BarLevel({
        style_class: 'slider',
        x_expand: true,
        y_align: Clutter.ActorAlign.CENTER,
    });
    message._gibsonBar = bar;
    message.titleLabel.get_parent().add_child(bar);
    const update = () => {
        bar.visible = notification.progress >= 0;
        bar.value = Math.max(0, notification.progress);
    };
    notification.connectObject('notify::progress', update, bar);
    update();
}

export class JobNotifications {
    // `capture(argv, done)` runs a program; `binary()` says the service's.
    constructor(capture, binary) {
        this._capture = capture;
        this._binary = binary;
        // By key: {notification, computer}; notification is null once dismissed.
        this._jobs = new Map();
        this._timeout = 0;
        this._enabled = true;

        this._injections = new InjectionManager();
        this._injections.overrideMethod(NotificationMessage.prototype, 'vfunc_map', original => function () {
            addBar(this);
            original.call(this);
        });
        this._poll();
    }

    destroy() {
        this._enabled = false;
        if (this._timeout)
            GLib.source_remove(this._timeout);
        this._timeout = 0;
        for (const {notification} of this._jobs.values())
            notification?.destroy();
        this._jobs.clear();
        this._injections.clear();
    }

    _poll() {
        this._timeout = 0;
        this._capture([this._binary(), 'jobs', '--tsv'], (ok, text) => {
            if (!this._enabled)
                return;
            // No answer says nothing about the jobs: they stay as they were.
            if (ok)
                this._update(text);
            this._timeout = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT,
                this._jobs.size ? BUSY_SECONDS : IDLE_SECONDS, () => {
                    this._poll();
                    return GLib.SOURCE_REMOVE;
                });
        });
    }

    _update(text) {
        const running = text.split('\n').map(line => line.split('\t'))
            .filter(fields => fields.length === 9 && fields[2] === 'running')
            // Longest running first, so jobs alike keep their numbers.
            .sort((a, b) => Number(b[5]) - Number(a[5]));
        const seen = new Set();
        const counts = new Map();
        for (const [computer, where, , label, progress, seconds, worker, message, id] of running) {
            // Attached jobs have no id: jobs alike are told apart by their order.
            const alike = [computer, label, id].join('\t');
            counts.set(alike, (counts.get(alike) ?? 0) + 1);
            const key = `${alike}\t${counts.get(alike)}`;
            seen.add(key);

            const place = where === 'here' ? `${computer} (here)` : computer;
            const fraction = progress === '-' ? -1 : Number(progress) / 100;
            const parts = [place];
            if (fraction >= 0)
                parts.push(`${progress}%`);
            parts.push(duration(Number(seconds)));
            if (worker)
                parts.push(worker);
            const values = {
                title: label || 'A job',
                body: message ? `${parts.join(' · ')}\n${message}` : parts.join(' · '),
                progress: fraction,
            };

            const job = this._jobs.get(key);
            if (job)
                job.notification?.set(values);
            else if (this._jobs.size < MAX_JOBS_SHOWN)
                this._add(key, place, values);
        }

        for (const [key, job] of this._jobs) {
            if (seen.has(key))
                continue;
            this._jobs.delete(key);
            // The list does not say how it ended, only that it no longer runs.
            job.notification?.set({
                body: `No longer running on ${job.place}`,
                progress: -1,
                resident: false,
                acknowledged: false,
            });
        }
    }

    _add(key, place, values) {
        const source = new MessageTray.Source({title: 'Gibson', iconName: ICON});
        Main.messageTray.add(source);
        const notification = new JobNotification({
            source,
            useBodyMarkup: false,
            // A click on it leaves it there while the job runs.
            resident: true,
            ...values,
        });
        const job = {notification, place};
        this._jobs.set(key, job);
        notification.connect('destroy', () => {
            job.notification = null;
        });
        source.addNotification(notification);
    }
}

function duration(seconds) {
    if (seconds < 60)
        return `${seconds} s`;
    if (seconds < 3600)
        return `${Math.floor(seconds / 60)} min`;
    const minutes = Math.floor((seconds % 3600) / 60);
    return `${Math.floor(seconds / 3600)} h${minutes ? ` ${minutes} min` : ''}`;
}
