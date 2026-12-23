# gibson
A 3D file manager inspired by the best hacker movie ever

Gibson turns your desktop background into a small 3D world that you build
yourself. You place objects anywhere on the floor, and each one points at
something: a file or folder (taller blocks for bigger files, colored by kind),
a web link (a pylon with a disc), or a command like `yolo` (a dark monolith
that runs in your terminal). Folders are doors: fly in and the folder opens as
a room. A gateway at the front of the world leads up to the folder above the
one the world was made from. Glide around with WASD, or press Tab and walk.
The world opens looking at this computer's own pad, with your objects in
front of it.

Around the world, the machine itself is laid out as a landscape:

| | |
|---|---|
| Sky | memory in use: calm, then amber, then red; swap shows as haze, memory pressure darkens it |
| Obelisk | this machine on a station pad: a stepped CPU pyramid glowing with package temperature, a pillar per core in a ring around it, in the middle of the pad, the pad's rim reddening as tasks stall waiting for CPU; RAM, swap and video tanks to its left (one video tank per GPU, each named from `pci.ids` in its hover card: cards with VRAM first, the biggest first, a dedicated card's and an AMD integrated GPU's carve-out; then an Intel integrated GPU, which has no VRAM, as shared memory, "shared" on the floor: the RAM its programs hold, from their fdinfo, out of half the RAM, as much as Windows lets such a GPU take), disks to its right, each tank in a column of its own; listening-port plates in a row along the front; the pad is only as wide as what stands on it |
| Memory | (on the station pad) a tank filled to memory in use, amber then red as it fills; swap in a second tank when present; a red line counts processes killed for lack of memory in the last hour |
| Circuits | a trace from the app that opened each connection to its server, wearing that app's icon when it is the only one talking there; pulses run out for new connections and in for accepted ones, red sparks mark failed attempts and resets, dashed traces are still connecting. Traffic with another Gibson computer has a wire per port in use: from the back of this pad (connections we opened) to that computer's plate for the port, or from our own plate for the port (connections it opened) to it, so each port's wire and its pulses show which port is sending and receiving; a port with no plate there ends at its pad's front edge |
| Sockets | small plates in a row along the front of the pad, one per listening port, with the port number painted on: green when only this machine can reach it, amber when it listens on the network; a port keeps its place while others come and go |
| Apps | a building per app and session service (from the user's cgroups, a few tiny reads each), in a block to the right of the pad and as deep as it, as tall as its memory, hotter with CPU, named on the floor; an app keeps its place until it exits. A terminal wears the icon of the one command running in it, and an AppImage the icon from its mount. A window running Claude Code has a lamp on its front: cyan while it works, amber while it waits for an answer, green once done (from its title and `~/.claude/sessions`, nothing to set up) |
| Containers | the same for Docker and podman containers, in a block to the left of the pad: long and low, with a lid in the engine's color and its mascot (a whale for Docker, a seal for podman) on the front; named by the engine only when a new one appears |
| River | download (near lane) and upload (far lane), wider and faster with traffic, in a channel that never changes size, muddied amber as TCP retransmits; still below 32 kB/s. The rates (↓ and ↑) stand just past the far lane's water, following it as it widens |
| Links | a lamp post per network interface on the near bank: lit while up, blue for a VPN, dark when down |
| Devices | the other devices on your local network, a small block each in a row on the near bank left of the lamp posts, the router first and taller with two antennas; lit when seen in the last 5 minutes. Hover for the name, address, MAC and maker. Off until Show Network Devices on the floor's menu (`scan-devices`; see Your network) |
| Wi-Fi | the Wi-Fi networks in range, a mast each right at the near bank's water edge, in order of their names (hidden ones last), taller for a stronger signal, named above its lamp: green for the one you are on, orange for an open one; a stone antenna on the lamp for the band (one tall bar at 2.4 GHz, two at 5, three short at 6) and a bead on the pole for the channel at a fixed height for that channel number (blue at 2.4 GHz, gold at 5 and 6; the pole is at least tall enough for every channel in the band). Your Wi-Fi card's lamp post moves from the bank to just behind your pad, and a trace runs from it to that mast (back down the middle, between the islands), and from each device seen through the same Wi-Fi. Hover for the signal, band and channel, security and how many access points. Off until Show Wi-Fi Networks on the floor's menu (`scan-wifi`; see Your network) |
| Computers | every other Gibson on the network as a smaller copy of the same station on a pad in front of the river: CPU pyramid (its load) with a thermometer column beside it (its temperature, grey while none is told, breathing above 90 °C), memory block and up to three disk blocks, its name on a banner behind the pad, a lamp post per network interface along its right side (green up, blue VPN, dark down, an antenna on a Wi-Fi card; not in low power mode), a strip along the front edge lit in its state's color (with the bar of a send or an update under way), and one port plate per listening port standing on that edge. There is no door: the whole pad pairs, browses (double-click) and takes dropped files, and lights a frame while files are dragged over it (see [Other computers](#other-computers)). It is joined to this pad by a right-angled bus |
| Figures | the system's services as small robots, and the generation workers in hard hats (see Worker figures); a file on its way to a computer is a worker too (cyan hat, with its bar), and the drops waiting behind it are cyan bricks in the same pile as the waiting jobs. While figures roam (Let Figures Roam on the floor's menu, `figures-roam`, on by default) they wander their ground and pads, idle workers standing too; hold Ctrl and they all run home |
| Stocks | an island past the far bank of the river: S&P 500 and MSFT, candles for 1, 3 or 7 days, green when a candle closed up and hot when it closed down; right-click the island for the range, how often it refreshes, and Refresh now. Off until Show Stocks on the floor's menu (`stocks` in `gibson.conf`) |
| Wall | (on the station pad) one tank per disk in the row beside the CPU, filled to how full it is, brighter while busy, frames reddened by I/O stalls |
| Commands | while running: a heartbeat plate, a memory column (right), a CPU column (left), lines to the hosts it talks to, and a status line; a green or red flash when it exits |

Hover anything for the exact numbers.

Above each app's building stands a live picture of its window: up to eight
of them, those in view and used most recently, at most five frames a second.
A window that is not changing sends none, and a minimized or covered one keeps
its last picture. The pictures stay on this computer. While they run, GNOME
shows its screen recording icon in the top bar, because that is what this is.
Ctrl+Shift+V, or Hide Window Pictures on the floor's menu, turns them off and
the icon with them, and Gibson remembers (`window-previews` in `gibson.conf`).

It is built to be left running forever: native C++, OpenGL and GTK 4 on
Wayland, no browser and no scripting runtime. It draws only when something
visibly changes, renders a frame in well under a millisecond on an integrated
GPU, and never touches a discrete one. Blocks are drawn in runs (a grid row,
a placed object, a part of the landscape) and a run out of view or past the
fog is skipped. The landscape samples the system once a
second and redraws only when a value moves a whole step; water, pulses and
heartbeats animate on a capped timer only while there is real activity. The
list of system services is asked of systemd less often (the unit files once a
minute, the loaded units every five seconds), since asking makes systemd scan
every unit folder. The camera draws at
most 120 frames a second, whatever the display's refresh. Labels
are rasterized again at most every two seconds, and a spinner in a window's
title does not count as a change. With
`telemetry=false` it goes back to zero frames and zero wakeups while idle.

## How it works

```
GNOME Shell extension
  launches gibson through Meta.WaylandClient, makes its window the desktop
  (below everything, all workspaces, not in alt-tab), restarts it if it exits,
  and pauses it while a maximized/fullscreen window or the lock screen covers it;
  shows a live clone of it in the overview instead of the wallpaper, covers the
  wallpaper until its first frame (no flash at login), and minimizes the
  workspace's windows when gibson asks (org.gnome.Shell, /com/supergamebuilder/Gibson/Shell)

gibson-supervisor (Windows, in place of the extension; src/desktop)
  starts gibson-desktop.exe at login (the Run key) with no console, logs its output to
  %LOCALAPPDATA%\gibson\gibson.log, restarts it if it exits (the same backoff), and
  covers the wallpaper until its first frame; gibson places its own window over the
  desktop icons and under every app on the primary monitor (src/ui/win/DesktopWindow),
  pauses while a maximized/fullscreen window or the lock screen covers it (CoverWatch),
  and lists, focuses and minimizes the open windows itself (WinShell)

gibson (C++20, GTK 4, one process)
  GtkGLArea ── instanced OpenGL: sky, floor, contact shadows, floor glows, blocks, flowing strips, thumbnails, text
  Gio        ── listing and lookups (worker thread), watching, open, trash, rename, new folder
  Pango      ── names, breadcrumb and live labels, rasterized into atlases off the main thread
  GTK        ── context menu (popover), dialogs, file chooser, drop target, hover card
  /proc, /sys── memory, CPU, network, TCP sockets and counters, disks, apps, containers,
                stalls (PSI), OOM kills, package temperature and throttling, links
                (worker thread, 1 Hz; only files that cost microseconds to read)
  Docker API ── container names, asked only when a container not seen before appears
  Mutter, PipeWire ── live window pictures: a ScreenCast session per window, scaled
                down on PipeWire's thread; none while paused or out of view

Commands run as
  <terminal> systemd-run --user --scope --unit=gibson-cmd-… -- $SHELL -ic '<command>'
  so the scope's cgroup gives the memory, CPU and processes of everything the
  command starts, and its exit code comes back through $XDG_RUNTIME_DIR/gibson.
```

The sources are in packages, each a static library that sees only its own
headers and those of the packages it depends on, so reaching across the
layering fails to compile. Lowest first:

| Package | Uses | |
|---|---|---|
| `src/util` | | text, uri and number formatting helpers, vector math |
| `src/desktop` | | being the desktop on Windows: `gibson-supervisor` (launch, restart with `RestartBackoff`, the cover; `LauncherConfig` for the PATH it gives Gibson) and `Placement`, where the window goes (no GLib, so it starts at login on its own) |
| `src/model` | util | what is shown, as plain data: entries, the parts of a 3D model, the theme, and the file format interfaces with their `FormatRegistry` |
| `src/meshes` | model, util | 3D model import: STL, OBJ and glTF; fit, simplify and cache |
| `src/formats` | model | the built-in file formats, each a matcher, a 3D model and a view (`builtin/`, from the pieces in `models/` and `views/`) |
| `src/system` | util | reading the machine: one `Probe` per source under `probes/` (through `HostFiles`, which tests fake), parsers per source (`MemoryParsers`, `NetParsers`, `CgroupParsers`…), `Advance` turning two samples into a snapshot, and `SystemMonitor` running the `Sampler` once a second; running commands (`CommandLaunch`, `CommandRunner`) |
| `src/config` | util | `gibson.conf` (`Config`): what it says, and changing one key while keeping the rest; a package of its own so the headless programs read it without the world, the 3D models or the file formats |
| `src/world` | model | the placed objects (`World`, a facade over `WorldStore`, `WorldPlacement`, `WorldFile` and `SaveDebounce`; what each kind of object is lives in the `ObjectKindRegistry` under `kinds/`; `WorldEntries`), the folder path (`Navigation`), and the file system: `EntryReader` (a file → an `Entry`), `DirectoryLister`, `EntryStat`, `FolderWatcher`, `FileOps`, `Thumbnails` |
| `src/share` | model, system, util | other computers: identity (a random id), the beacon and its `PeerTable` state machine, channels over ssh (`Channel`, `Transport`: the `ssh` client out, a private socket in), the live-stats links, and the file transfer (`ShareService`, a thin facade over the pieces: `Discovery`, `HostProbe` (computers added by address, `hosts=`), `LinkManager`, `SendQueues`, `FetchCache`…, with `ShareFs` doing every disk access under the shared folder, and the wire protocol as routers of handlers: `ConnectionRouter`, `BulkRouter`, `ControlRouter`, put together by `MakeBuiltinProtocol`) |
| `src/web` | system | the terminal page for browsers (off until `web-terminals=true`): a tiny HTTPS and WebSocket server (`WebServer`, `WebStream` for the TLS, `Http`, `WebSocket`), the PIN login (`WebAuth`), and the tmux sessions of Gibson's commands (`Tmux`) bridged to a pty; the page and xterm.js (`third_party/xterm`) are compiled in. Not built on Windows |
| `src/webhost` | web, share | the web server with the computers around and their files, and the sign-in file, as the desktop runs it, or the service while the desktop is off (not built on Windows) |
| `src/attach` | | `gibson-attach`, run inside the terminal for a remote command: it joins the terminal to the stream over a private unix socket (no GTK; installed beside `gibson`) |
| `src/exec` | gen | `gibson-exec`, which runs a command on a paired computer from a terminal, the way `gibson-gen` runs jobs: it finds the computer through the running Gibson and connects with this computer's identity (no GTK; not on Windows) |
| `src/llm` | share, util | the OpenAI-compatible endpoint (off until `llm-api=true`): `LlmApiServer` (plain HTTP on 127.0.0.1, one thread a request), `LlmRouter` (which computer serves a model and has room), `LlmModels`, `LlmRequest`, and `StartLlmEndpoint`, which joins it to a running `ShareService`; it is handed two functions and never sees the service |
| `src/gen` | share | `gibson-gen`, which runs asset generation jobs (attached or detached) on a paired computer: it asks the running Gibson who is paired over a private socket (`LocalApi`) and talks to them itself with this computer's identity (no GTK; installed beside `gibson`) |
| `src/headless` | share, world | `gibson`, the Gibson service (the desktop attaches to it; on a computer with no screen it is all there is): the `ShareService` on a plain GLib main loop with the system sampling, `gibson pair <computer>`, the private control socket it is asked on (`Control`, `ControlServer`), and the log lines it writes instead of drawing (`PeerLog`). No GTK, GL or PipeWire; not on Windows |
| `src/render` | model | layout and culling; the `Scene` (its parts under `scene/`: animation, blocks, shadows, labels, picking); the `Camera` (under `camera/`: inertia, glide, flights, walking); and the OpenGL `GlRenderer`, a list of passes under `passes/` (sky, floor, blocks, shadows, floor strips, textured quads) |
| `src/landscape` | render, system | the live system as a list of `LandPart`s under `parts/` (sky, CPU, memory, circuits, apps, containers, sockets, river, links, doors, wall, commands, symlinks), each quantizing its slice of a snapshot and drawing it with the builders beside them (`Obelisk`, `MemoryTank`, `River`…); `MakeBuiltinParts` lists them, `Landscape` runs them and decides when to redraw (`RedrawTracker`), and `LandAtlas` holds the label and icon pictures; a door and an island come from `PeerSlots`, `DoorBuilder`, `IslandBuilder` and `PeerText` |
| `src/ui` | everything | the window and the app's parts, wired by `App`: `PointerInput` and `KeyboardInput` (with `ObjectDrag`, `HeldKeys` and the key binding table in `Keymap`), the `Navigator` (a `NavigationStack`, the `WorldLoader` and `BrowseLoader`, `Places`, the `Presenter` and the `LocationPrompt`), `Highlights`, `FrameLoop`, `FileActions`, `WorldActions` (a facade over `ObjectPlacer`, `ObjectEditor`, `ObjectAssigner`, `LookActions` and `CommandActions`, with the dialogs of each object kind in `kinds/`), `LiveMarks`, `Sharing` (a facade over `ShareHost`, `PeerDirectory`, `ShareNotifier`, `DoorActions`, `HostActions` (Add Computer…, with `HostSetup`'s plain parts) and `RemoteFiles`, under `sharing/`), the `ActionRegistry` under `actions/` that every menu action is registered in, `ThemeWatch`, `PauseControl`, the menus (`Menus`, `ContextMenu`) and dialogs (`NameDialog`, `FormDialog`) |

Logic lives in plain functions wherever it can (parsing, layout, picking,
what the landscape draws, what a key means, hover-card text), so the tests run
without a display or a GL context: `make test`. Each package has its own test
program under `tests/<package>/` (`build/tests/gibson_<package>_tests`),
linking only that package.

## Extending

### A file format

Every kind of entry (folder, image, web link, command, the gateway out) is a
`FileFormat` made of three parts:

| | |
|---|---|
| `FormatMatcher` | how a file is recognized: a score from its mime type, name or being a folder; the highest score wins |
| `FormatModel` | what it looks like: its 3D shape (up to five blocks) and colors in both themes |
| `FormatView` | how it shows itself: the hover card's text and the context menu |

and `FormatTraits` (a role such as `Container` or `Command`, whether to fetch
a thumbnail or an app icon, and the behaviour the app asks for: `OpensAsRoom`,
`IsFolder`, `Runs`, `Draggable`, `ChangeableLook`; a new role changes only
those). To add one, say STL models:

1. Write `src/formats/builtin/Stl.cpp` returning a `FileFormat`: a
   `MimeMatcher` for `model/stl` and the `stl` extension, a model (reuse
   `BlockModel` with a new `Tint`, or write a new one under `models/`), and a
   view (reuse `FileView`, or derive from it).
2. Declare it in `BuiltinFormats.h` and add it in `MakeBuiltinFormats`.
3. Add its sources to `src/formats/CMakeLists.txt`, and a test under
   `tests/formats/`.

Nothing else changes: the lister, layout, scene, hover card and menus all ask
the registry.

### A system signal

1. Add the raw counters to `SystemSample` (`src/system/Sample.h`) and the
   finished values to `SystemSnapshot` (`SystemMonitor.h`).
2. Write a `Probe` under `src/system/probes/` that reads them through
   `HostFiles` (put any parsing in a pure function next to the others), and
   add it in `MakeHostProbes` (`Sampler.cpp`).
3. Turn two samples into the snapshot's values in an `Advance…` step, and add
   it to `BuiltinAdvanceSteps` (`Advance.cpp`).
4. Test the parsing, the probe (with `FakeFiles`) and the step.

### A landscape part

Show the new value with a `LandPart` under `src/landscape/parts/`:
`Update` quantizes it from each snapshot (`Snap`, so jitter never redraws),
`Build` adds its blocks, strips, labels and hover boxes, and `MotionAt` says
whether it needs frames. Add it to `MakeBuiltinParts` (`parts/BuiltinParts.cpp`,
in the order it should run), or call `Landscape::AddPart`; its blocks become a
culling range of their own. Parts share a
`LandContext`, so one can hand a value on to a later one (the circuits hand
their remote hosts on to the command gauges).

### A menu action

Every item in a context menu names an action ("open", "peer-forget"...), and
each feature registers its own in `Register(ActionRegistry&)`:

1. Add the handler where the feature lives, e.g. in `FileActions::Register`:
   `actions.Add("duplicate", [this](const std::string& uri) { Duplicate(uri); });`.
   The handler gets what the menu was opened on (the current folder, on the floor).
2. Put an item with that name in the menu: `Menus.cpp` for the floor, doors and
   remote rooms, a format's `FormatView::ItemMenu` for an entry, or an
   `EntryMenuContributor` (see `BuiltinEntryMenuContributors`) for a section
   that belongs to a feature, not a format.
3. For a key, add a line to the `Bindings` table in `Keymap.cpp`.

`App` installs the whole registry as `scene.*`; there is no switch to extend.

### A plugin (remote execution and visibility)

A plugin is one feature that reaches across the paired link. Remote commands
(`ExecPlugin`), remote updates (`UpdatePlugin`) and asset generation
(`GenPlugin`) are plugins like any other (`src/share/Plugin.cpp`). A `Plugin` has an `Id()` and `Contribute(PluginHost&)`,
which may add:

- `AddVerb(handler, gate)`: a request paired computers can make (a `BulkHandler`:
  `Verb()`, `FieldCount()`, `Handle`). The `VerbGate` (`allowed`, `refusal`) is
  the one place a setting turns it off, so a handler never checks it itself.
- `AddControl(handler)`: a frame on the long-lived control link.
- `AddService(spec)`: a service recognised by port (below).

`LlmPlugin` is the smallest of them: the verb `LLM` (a request for this computer's
language model server, answered as the exec stream is) behind `llm-serve`, and
the control frame `LLMMODELS`, which goes to every link (not only to computers
that watch, so a computer with no screen hears it too).

Give it to `ShareService::AddPlugin` before `Start()` (the built-in ones are added
in its constructor) and test it as in `tests/share/PluginTest.cpp` and
`tests/share/ServiceTest.cpp`. `GenPlugin` is the fullest example: its verbs
(`GEN` and `GENCAPS`, in `handlers/GenHandler.cpp`, with the frames as pure
functions in `Generation.h`) sit behind two gates, `generate` and then a
`gen-command` being set, and stream a child process's output and files both
ways. `GENSTATUS` (behind `generate` alone) reports the running jobs, each
with a `GenJobState` on the `GenBoard` kept from its worker's `PROGRESS`
lines, and the control link's `GENJOB` frames carry them to watching
computers. Detached jobs (`GENSTART`, `GENJOBS`, `GENATTACH`, `GENFETCH`,
`GENCANCEL`, `GENREMOVE`, in `handlers/GenJobHandlers.cpp`) live in `GenJobs`:
their folders, the line, the supervisor that outlives Gibson, and picking
them up again when it starts. `GenJobs` also holds the slots every running
job takes, attached or detached; what may run side by side and who starts
next are pure functions in `GenSlots.h`. The same board and callbacks serve
both, so a detached job looks like any other to `GENSTATUS`, the figures and
the notification. Only the core of the protocol (hello,
files, the control link) is in `MakeBuiltinProtocol`.

### A service on the islands

Every island, this computer's and each paired one's, shows a plate per
listening port (green: this machine only; amber: reachable from the network).
A port a service claims also shows that service's picture over the plate, and
a service installed but not running shows dim on the other computers' islands.
A service is one file, no code: `data/services/<name>.ini`

    id=ollama
    label=Ollama
    ports=11434
    binaries=/usr/bin/ollama, ~/.local/bin/ollama
    icon=icons/ollama.svg
    model=icons/services/ollama.glb

`icon` and `model` are files under the data folders, so another file replaces
them. A unit that is not a service of its own still wears a picture on its
robot when `data/services/<name>.ini` names it (`units` for that exact name,
`prefix` when the name continues with `-` or `_`). The robot itself is
`data/icons/services/figure/figure.ini`. A file in `~/.config/gibson/icons/` replaces
that figure.

A service may also list `cmdline` patterns (`*comfy*`). The port still means it
is installed, and it means it is running only when the program, its folder or
its arguments match, so another program on that port is not taken for it. The
computer that checked tells the others the service's id.

Files are read once at start from the system data folders, `~/.local/share/gibson/services/`
and `~/.config/gibson/services/` (later ones replace earlier ones of the same id).
Ports travel in the `STATS` frame as a trailer (`SVC <n> <port> <flags>...`, two
bytes a port, at most 24, sent only while another computer watches and only when
the set changes); the receiving computer resolves each port to a service through
its own catalog, so no pictures travel. Computers older than this change drop
the new frame's trailer as malformed, so update both ends together.

### A sharing message

For a request or frame of your own, write a plugin (above). The wire protocol
is three routers of handlers, one per kind of connection; the first line of a
connection is a `ConnectionHandler`, added in `MakeBuiltinProtocol`
(`BuiltinProtocol.cpp`). Whoever is connected got in through ssh, so no handler
asks who it is.

### A kind of world object

Besides paths, links, commands and unassigned icons, an object can be anything
with an `ObjectKind` (`src/world/kinds/`): its id (the `type` in the world
file), whether it has a target or is backed by a file, its uri, how it
describes itself as an `Entry`, what Copy puts on the clipboard, and `Load` and
`Save` for its own keys in the file (what no kind claims is kept in
`WorldObject::properties`). Add it in `MakeBuiltinKinds`. To let the user make
and edit it, add an `ObjectKindUi` (`src/ui/kinds/`) in `MakeBuiltinKindUis`:
its dialog gives the `add-<id>`, `assign-<id>` and edit actions for free.

## Build

Fedora:

```sh
sudo dnf install gtk4-devel libepoxy-devel pango-devel gdk-pixbuf2-devel openssl-devel pipewire-devel gtest-devel cmake ninja-build gcc-c++
make deps-check
make build
```

Windows, with [MSYS2](https://www.msys2.org/) UCRT64 (GTK 4's Windows toolchain):

```sh
pacman -S mingw-w64-ucrt-x86_64-gtk4 mingw-w64-ucrt-x86_64-libepoxy mingw-w64-ucrt-x86_64-pango mingw-w64-ucrt-x86_64-gdk-pixbuf2 mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gtest make
make deps-check
make build
```

`make install` makes Gibson the desktop, as the GNOME extension does on Linux:
`gibson-supervisor.exe` starts it at every login (the `Gibson` value under
`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`) and again if it exits,
with no console; its output is in `%LOCALAPPDATA%\gibson\gibson.log`. It covers
the desktop icons on the primary monitor (the work area, so the taskbar stays),
stays under every app and on every virtual desktop, has no taskbar button or
Alt-Tab entry, and survives Show Desktop (Win+D) and Explorer restarting. It
pauses while a window is maximized or fullscreen on the primary monitor in front
of it, and while the session is locked. App buildings wear the program's icon
and focus its window when clicked; clicking the bare floor minimizes this
virtual desktop's windows. Live window pictures are taken by Gibson itself
(PrintWindow), 5 a second while a window changes and less often while it does
not; elevated windows have none. Notifications are balloons from the
notification area; ones with buttons are answered in Gibson's window. `make
reload` restarts it on a new build, `make uninstall` stops it and removes it
from login. `make dev` (`gibson-desktop --windowed`) still runs it in a normal window.
`./start.sh` opens that window, and while it is open the desktop steps aside
(the extension here, gibson-supervisor on Windows) so this window is the one the
other computers see. Alt+Enter fills it; Esc returns to the window.
There is no Task View counterpart of the overview's live clone.

Allow UDP `47615` in Windows Defender Firewall so beacons are heard. Gibson has no TCP port: the computers reach each other with ssh (OpenSSH's `ssh.exe` is what dials; the Windows side of `gibson-attach --stdio`, which an sshd there would run, is not written yet, so a Windows computer can log in to others but is not yet reached over ssh itself). A `run.script` job runs in PowerShell here and in bash on Linux. `make remote-update` is still the Linux deploy script, and `make test-asan` stays on Linux.

## Run

```sh
make test                             # builds and runs the unit tests (GoogleTest: sudo dnf install gtest-devel)
make test-asan                        # the same with AddressSanitizer and UBSan, in build-asan/ (low priority, half the cores)
make test-slow                        # the slow tests (label `slow`): whole computers as qemu guests, with real sshd between them
make dev                              # in a normal window
make dev ARGS=--root=$HOME/Downloads  # another folder
make install                          # binaries (gibson-desktop, gibson, gibson-attach, gibson-gen) + GNOME extension (Windows: gibson-supervisor)
make install -- --headless            # a computer with no screen: the same as install-headless, built with no display
make install-headless                 # the same service (a launchd agent on macOS); headless build only where GTK 4 is missing
make macos-cross                      # on Linux: the headless programs for a Mac, packed with their libraries (see A Mac)
make rpi-cross                        # on Linux: Gibson for a 64-bit Raspberry Pi (see A Raspberry Pi)
make live                             # a bootable Fedora ISO: desktop or console (see A live PC)
make reload                           # install, and restart the desktop (or gibson) on the new build
```

On a computer with no screen, `make build` builds only what needs no display
(`gibson`, `gibson-gen`, `gibson-exec`, `gibson-attach`) when GTK 4 is
not installed, or when asked with `HEADLESS=ON`; then GLib and OpenSSL are all
it needs (`./install.sh --headless` installs them, or on Fedora `sudo dnf install
glib2-devel openssl-devel glib-networking cmake ninja-build gcc-c++`; `make
deps-check HEADLESS=ON` checks). `HEADLESS=OFF` insists on the desktop.

`make build`, `make install` and `make reload` leave the tests out (so an update
does not compile them); `make test` turns them on, as does `TESTS=ON make build`.

**Slow tests.** `make test` skips anything labelled `slow`. `make test-slow` registers and runs
them (`-DGIBSON_SLOW_TESTS=ON`): `tests/vm/two-vm-ssh.sh` boots two Fedora cloud guests on a
private LAN (qemu with KVM; the image, about 500 MB, is downloaded once into
`~/.cache/gibson-vm`, checked against Fedora's checksum) and puts the built programs in each,
then checks that beacons cross the network, one pairs with the other by logging in, a command
runs there as `gibson` with its exit code, a computer ssh turns away is refused with the
reason, and the two find each other again after a restart. A test that cannot run here (no
qemu, KVM, or network for the image) is reported skipped. `GIBSON_VM_KEEP=1` leaves the guests'
logs behind, `GIBSON_VM_IMAGE_URL` picks another image; `tests/vm/lib.sh` has the helpers for
more guest tests.

A source tree without a `tests/` folder builds too, with the tests off.

After the first `make install`, log out and back in once (GNOME Wayland only
loads new extensions at login), then:

```sh
gnome-extensions enable gibson@supergamebuilder.com
```

The extension starts Gibson as your desktop from then on. To try a new build,
`make reload`: it installs it and stops the running desktop, which the
extension brings back up from the new binary in about a second, with no
logout. A change to `extension/extension.js` still needs a new session; to try
one without logging out, run `dbus-run-session -- gnome-shell --nested --wayland`
and enable the extension in there. Its output goes to
the journal: `journalctl --user -t gibson -f`. Remove it with `make uninstall`.

### A computer with no screen

The programs: `gibson` is the service (`gibson.service`, a systemd user
service), which shares, pairs, runs the jobs and takes the updates, with a
screen or without one; `gibson-desktop` is the desktop, which the GNOME
extension (`gibson@supergamebuilder.com`) launches and which attaches to the
service; on Windows `gibson-supervisor.exe` does the extension's part.

A server, or a GPU box in a cupboard, runs `gibson` instead: the same
Gibson for the other computers (a pad and a door on their screens, its live
stats while they look, pairing, the shared folder, remote commands, generation
jobs and updates, as its `gibson.conf` allows them), with no window, GL, GTK or
GNOME. What the desktop would show goes to its log.

```sh
./install.sh --headless                      # the packages (Fedora, Rocky, Alma, Debian, Ubuntu), lingering, then make install-headless
make install -- --headless                   # build with no display, install, enable and start the service
make install-headless                        # or by hand: build (headless where there is no GTK 4), install, enable and start the service
sudo loginctl enable-linger $USER            # once, by hand: keep it running with nobody logged in, and start it at boot
journalctl --user -u gibson -f      # its log
gibson status                       # its name, id, ssh port, what it allows, who it is paired with
gibson jobs                         # the jobs running here and on the paired computers online, and those waiting
```

It runs as `~/.config/systemd/user/gibson.service` (restarted when it
fails; `systemctl --user stop gibson` stops it). Only Gibson's own
process is stopped with it, so detached jobs and an update being installed
outlive a restart, as they outlive the desktop Gibson.

**Reaching it.** There is no Gibson port and no code to compare: other computers
log in to it with ssh, as the user that runs it, and `gibson-attach --stdio`
(which sshd starts) joins that login to the private socket of the running
Gibson (`$XDG_RUNTIME_DIR/gibson/share.sock`, which only this user can open).
Whoever ssh lets in is trusted, so give the other computers' keys a place in
`~/.ssh/authorized_keys` there, and make sure the computer that dials knows its
host key (`ssh user@host` once). **The trust model, plainly:** the login is the
only proof. The id each Gibson sends only tells computers apart (it is a random
value, not a secret): anyone who can log in as that user can claim any id and
is paired, and could run commands there as that user anyway. Guard the keys in
`authorized_keys`, not the ids. From a computer with a screen, double-click
its door; the first time that logs in, and the door turns paired. From the
headless one:

```sh
gibson pair studio      # log in to the computer called studio (as its door shows it) with ssh
```

It writes how that went to its log. Both computers need a key that the other
accepts for the pairing to go both ways; one way is enough for the one that
logs in to browse, send and run, and the one it logged in to then shows it as
paired too (the door of a computer that logged in is kept as paired). `pair`
talks to the running service over `$XDG_RUNTIME_DIR/gibson/headless.sock`,
which only this user can open.

**What it allows** is in its `gibson.conf` as usual (`remote-commands=true`,
`generate=true`, `share=`...; `make install-headless` sets up the `run` worker
as `make install` does). `updates=auto` lets paired computers update it (Update
Gibson There, or `gibson-update`): it builds headless, keeps the old binary as
`gibson.prev` and restarts the service. With `updates=ask`, the
default, there is nobody to ask, so it refuses updates as `updates=off` does.
`sharing=false` leaves it nothing to do: it exits and is not restarted. Only
one Gibson of a user shares at a time: while the desktop Gibson runs,
`gibson` waits and tries again every ten seconds. `make uninstall`
removes the service too.

**From a computer that has the desktop.** Right-click the floor and choose Run
Headless Only. That writes `headless-only=true`, starts `gibson` (the
program `make install` puts beside `gibson`; the user service is written then
if `make install-headless` was never run), and tells the extension not to bring
the window back, so the wallpaper returns and the other computers still see
this one. An extension loaded before it knew how to step aside is turned off
for the session instead (it would have brought the window straight back).
Bring the desktop back with `gibson-desktop --desktop`, which turns that extension on again.

**From the top bar.** The extension puts Gibson's icon on the top bar. Its menu
is a list of switches, as the accessibility menu is. **Display as Wallpaper** does
what Run Headless Only and `gibson-desktop --desktop` do (`gibson-desktop --headless-only` is
its half from a terminal). Below it are the floor menu's toggles: low power,
roaming figures, window pictures, stocks, network devices, Wi-Fi networks,
browser terminals, remote commands and jobs as notifications. While the desktop runs, the desktop
applies them at once, as from its own menu. Otherwise they are written to
`gibson.conf`, and the service restarts for the ones it reads. These toggles
are on the top bar only: the floor menu leaves them out (on Windows, with no
top bar, it keeps them). With **Jobs as Notifications** on (it is off by
default, and applies at once), running jobs, here and on the paired computers
online, show as regular notifications, one each with a progress bar, updated in
place (at most six). `gibson jobs` in a terminal lists them all, with those
waiting. While the browser terminals are on,
**Show Browser Terminals QR Code…** shows their sign-in code with no window of
the desktop's.
**Advanced Settings…** opens a window holding the rest of `gibson.conf`, laid
out as GNOME Settings is: its sections in a sidebar, and a search over them
all above the section shown (or type anywhere). Its sections are sharing, the
shared folder, hosts, updates, generation jobs (their memory cap, and under
**Workers** how many jobs of each kind run at once: `[gen-resources]`), and the
language models. Its **Restart Gibson** button has Gibson read the file again.
Nothing in that window applies until then. The same window opens with
`gnome-extensions prefs gibson@supergamebuilder.com`. A new
extension takes effect in the next GNOME session (log out and back in).

### A live PC

A stick that boots a PC and leaves that PC's disk alone. GRUB offers two
entries and, after 10 seconds, starts the first:

- **Gibson** is the desktop. GNOME logs in as `gibson` and the extension
  starts Gibson as the wallpaper.
- **Gibson console** is a text console, logged in as `gibson`, with
  `gibson` so other Gibsons on the network see this machine.

Every boot shows the menu again. Pair from a computer with a screen
(double-click the door; ssh has to let it in as `gibson` here, so add its key to
`~/.ssh/authorized_keys`).
Wi-Fi is `nmtui`.

What survives a reboot is the partition labeled `GIBSON` on the stick:
identity, `gibson.conf`, who is paired, the world, and `~/Public`. The first
boot of an empty one writes `updates=off` (the stick has no compiler) and
`share=~/Public`. Sharing stays on. Remote commands stay off. A boot with no
partition labeled `GIBSON` keeps nothing, and the console says so.

```sh
make live                                      # dist/gibson-live-x86_64.iso (Fedora, root, lorax, xorriso)
sudo scripts/live-usb.sh --yes /dev/sdX        # writes the ISO and adds the persistence partition
```

`make live` needs the desktop build dependencies. The image is large because
it contains GNOME, and it is x86_64 only. `scripts/live-qemu.sh` boots both
menu entries under qemu and checks that the console fingerprint survives a
reboot.

### A Mac

macOS runs the headless Gibson only (`gibson`, `gibson-gen`,
`gibson-exec`, `gibson-attach`, `gibson-audit`; there is no Gibson desktop
there), as a launchd agent in place of the systemd service. Pairing, the
shared folder, remote commands, generation jobs and `gibson status |
pair` work as above (a Mac is reached through its Remote Login: System Settings,
General, Sharing). Two ways to get it:

```sh
# On the Mac, with Homebrew: builds there, and updates from paired computers build there too.
xcode-select --install
brew install glib glib-networking openssl@3 pkg-config cmake ninja
make install-headless

# On Linux, with osxcross (https://github.com/tpoechtrager/osxcross): a copy carrying its libraries.
make macos-cross                    # ARCH=x86_64 for an Intel Mac; dist/gibson-macos-arm64.tar.gz
# then on the Mac, which needs nothing installed:
tar -xzf gibson-macos-arm64.tar.gz && gibson-macos-arm64/install.sh
```

`make macos-cross` gets GLib, OpenSSL and glib-networking for the Mac from
MacPorts' binary packages the first time, builds against them, and packs the
programs with those libraries (and GIO's TLS module, still used by stocks and web terminals) under `lib/gibson`.
`install.sh` copies them into `~/.local`, signs them again ad hoc (Apple silicon
runs no unsigned code), and starts the agent; `--no-service` only installs the
files, `--uninstall` removes them.

The agent is `~/Library/LaunchAgents/com.supergamebuilder.Gibson.plist`
(restarted when it fails; only Gibson's own process stops with it, as
`KillMode=process` does), its log `~/Library/Logs/gibson.log`.
`launchctl kickstart -k gui/$(id -u)/com.supergamebuilder.Gibson`
restarts it, `make uninstall` removes it. A user's agents start at login: for a
Mac nobody logs in to, turn on automatic login. If the other computers do not
see it, allow `gibson` in System Settings, Privacy & Security, Local
Network, and incoming connections in the firewall.

What its pad shows the others: CPU (each core), memory and swap, its disks (one
per APFS container), the network rates and its interfaces (Wi-Fi, wired ports
on a network, VPN tunnels carrying an address). Not there yet: listening ports,
temperature, GPUs, the devices and Wi-Fi networks around it. Remote commands
run in the user's shell with no systemd scope around them.

### A Raspberry Pi

A 64-bit Raspberry Pi runs a build made on a faster computer. `make rpi-cross`
cross-compiles Gibson and packs `dist/gibson-rpi-arm64.tar.gz`, linked against
Debian 13's libraries, which the current 64-bit Raspberry Pi OS ships. The
window needs GTK 4.10 or newer, so this build is for that release. On the Pi:

```sh
tar -xzf gibson-rpi-arm64.tar.gz && gibson-rpi-arm64/install.sh
gibson-desktop --windowed
```

`install.sh` installs GTK 4 and the other libraries from the Pi's own packages
and copies the programs into `~/.local`. Raspberry Pi OS opens Gibson in a
window. A Pi that runs GNOME also gets the shell extension, and can enable it
the usual way after one login. For a Pi with no screen, `install.sh --headless`
starts `gibson` as a user service, the same as `make install-headless`.
On a Pi that struggles to draw the window, Low Power Mode is in the floor's
menu (see On a weak computer).

### Rented computers (VPS)

To spread work over servers you rent (CPU or GPU, any provider), add each one
from Gibson: right-click the floor, **Add Computer…**, and give its SSH
address (`root@203.0.113.7`). With **Set Gibson up there** ticked, Gibson
does the rest in the background, with one notification following it:

1. the first time this computer talks to it, shows its SSH host key
   fingerprints and goes on only once you choose Trust It (check them against
   the provider's panel or console when it shows them); the key is kept in
   `~/.ssh/known_hosts`, and every later login stops if it changes. Nothing,
   the password least of all, is sent before that;
2. logs in with your SSH key. When the provider gave you a password instead,
   type it in the dialog's **Password** field: Gibson uses it once to put your
   key there (making you one in `~/.ssh/id_ed25519` if you have none), on the
   account and on `root` through `sudo`, and then forgets it. With `root@…` it
   also tries `ubuntu` and `debian`, the accounts cloud images often give
   instead. The password goes to `ssh` through a small helper (`ssh-askpass`)
   and to the server on the script's input: never into a file or a command
   line, never into `gibson.conf`. Change it on the server afterwards if you
   like; Gibson only uses the key from then on;
3. installs the build tools (Ubuntu, Debian, Fedora, Rocky or Alma);
4. makes a `gibson` account with the same key, keeps its services running with
   nobody logged in (`loginctl enable-linger`), and adds 2 GB of swap to a
   machine with less than 2 GB of memory and none, so the build fits (no port is
   opened: Gibson there is reached through the ssh that is already open);
5. sends this Gibson's source (as Update Gibson There does);
6. builds it headless and starts the `gibson` service (see A computer
   with no screen), with `remote-commands=true`, `updates=auto` and generation
   jobs on, and, when `nvidia-smi` finds GPUs, a job per GPU plus one on the CPU
   (`gen-jobs`, `[gen-resources]`; the GPU drivers must be there already).
   With podman or docker on your computer (`sudo dnf install podman`), the build
   runs here, on your cores, in a container of the server's own system (Ubuntu,
   Debian, Fedora, Rocky or Alma, the same processor), and only the programs are
   sent. The server then needs only what they run on: the packages holding the
   libraries they link to, which that container's own package manager names
   (`libglib2.0-0t64` on Ubuntu 24.04, `libglib2.0-0` on Debian 12, `glib2` on
   Fedora), plus glib-networking, python3, rsync and make. A new one-core server
   is ready in about 10 seconds once your computer has built for its system, and
   in about a minute the first time (the container's image is made once per
   system, the build is kept in `~/.cache/gibson/vps-build`, and the next run only
   compiles what changed). The compilers come after, in the background (for
   updates sent to it, which compile there, and for jobs that compile; a job that
   needs `gcc` in its first minute may have to run again; their log is
   `/var/log/gibson-build-tools.log` there). Without podman or docker, or with
   `VPS_BUILD=there`, it all installs first and compiles on the server, which
   takes a while on one core;
6. adds `gibson@<address>` to `hosts=` in your `gibson.conf`, waits for its door and pairs with it.

There is no code to compare and nothing else to set up: Gibson reads the
server's id over SSH, and pairing is logging in to it with your key as
`gibson`. Its pad then stands in front of the river like any other paired
computer's, and runs what you send it:

```sh
gibson-run --peer auto --needs gpu -c 'python3 inputs/train.py' --input train.py   # wherever a GPU is free now
gibson-run --peer auto --requires blender -c 'blender -b inputs/s.blend -a' --input s.blend   # wherever Blender is
gibson-run --peer 'gibson on vps1' -- nproc
gibson-exec --peer 'gibson on vps1'                                                 # a shell there
```

`--peer auto` (gibson-run, and `gibson-gen run` and `start`) asks every paired
computer online how busy it is and sends the job where it starts now, the one
with the most room left first, or else to the shortest line, and says which on
stderr. Only computers that offer every capability the job requires
(`--requires`, see Capabilities under Other computers) are asked to take it; a
computer that allows none of what the job needs (`gpu=0`) never gets it. When
none online offers what it requires, it exits 70 and says what each one offers.

A computer added by address is reached by your computer, not found by
beacons: every 30 seconds Gibson logs in to each `hosts=` entry (`host`,
`account@host` or `account@host:sshport`) with ssh and asks who it is, and
shows a door for the answer. Your computer dials out, so a home router needs
nothing, and the server needs nothing but its ssh: Gibson has no port of its own
to open or to put in a provider's firewall. Until ssh lets you in the notification
says so, and the door appears by itself once it does. What gets in is what
your key gets in, and nothing else does. Paired computers can run anything on it
as `gibson`: only add servers you would give your SSH key to.

Untick **Set Gibson up there** to add a server that already runs
`gibson`: Gibson then only asks it over SSH who it is, and pairs.
Running Add Computer… again on a server that is set up updates it. Right-click
its door for **Remove Computer**: it is taken out of `hosts=` and forgotten,
and Gibson keeps running there until you run `make uninstall` in `~/git/gibson`
there. The setup's details are logged in
`~/.local/share/gibson/vps/<host>.log`. Without the menu, the same setup is

```sh
make vps-install REMOTE=root@203.0.113.7         # VPS_USER=gibson; VPS_SSH_OPTS="-i ~/.ssh/vps" for another key
```

after which Add Computer… with the box unticked pairs it, or add
`hosts=gibson@203.0.113.7` to `gibson.conf` and double-click its door.

### Generating assets on another computer from a terminal

`gibson-gen` (installed beside `gibson`) runs jobs on a paired computer that
has `generate=true` and a `gen-command` (see Other computers). Gibson must be
running here with sharing on: it is how `gibson-gen` finds the others.

```sh
gibson-gen peers [--json]                 # paired computers: name, fingerprint, online, address and port
gibson-gen offers [--json]                # those online: address, capabilities and free slots now
gibson-gen caps --peer studio             # what the worker there can make, as JSON
gibson-gen status --peer studio [--json]  # what its jobs are doing: progress, time left, last lines
gibson-gen run --peer studio --spec spec.json --input key.png --out out/ [--label fire-wall-clip] [--needs gpu] [--requires blender]
```

`--peer` is a computer's name (or just its user, `yuri` for "Yuri on fedora") or the start of its fingerprint. `run` prints the
worker's log lines on stderr, writes the files it made into `--out` (those in
subfolders of its `out/` into the same subfolders), and exits
with the worker's exit code, or 70 when the job could not run (not paired,
offline, refused, cancelled, connection lost); Ctrl+C cancels the job there.

A job that takes hours is better sent **detached**: it does not need this
computer to stay connected, it survives the other computer's Gibson
restarting (an update, a crash), and its files wait there until you come for
them.

```sh
gibson-gen start --peer studio --spec spec.json [--input key.png]... [--label text] [--needs gpu]... [--requires blender]...  # prints the job's id
gibson-gen jobs --peer studio [--json]                     # its detached jobs: waiting, running, ended
gibson-gen attach --peer studio <id> [--from N]            # its log from line N, live until it ends
gibson-gen fetch --peer studio <id> --out out/ [--keep]    # its files; removes it there unless --keep
gibson-gen cancel --peer studio <id>                       # out of the line, or stopped (its files stay)
gibson-gen remove --peer studio <id>                       # an ended job and its files, gone
gibson-gen stop-service --peer studio <service>            # runs the stop command of a service a job left running there
```

A computer keeps the last 100 ended jobs (`gen-jobs-kept` in `gibson.conf`, 1
to 500; also **Finished Jobs Kept** in the top bar menu and in Advanced
Settings, with no restart). Past that the oldest is removed, its log and files
too, fetched or not; one that ended within the last hour always stays. Up to 100
more may be waiting or running.

When that computer has no room for it (see Several jobs at once under Other
computers), a detached job waits in line; `start` says where it went
("queued, 2nd in line"). An attached `run` never waits: it is refused with
"Busy with another job." when it would have to. `--needs gpu` (repeatable:
`--needs gpu --needs cpu`) says what the job takes there; a job that names
nothing needs `cpu`. `--requires blender` (repeatable, or `"requires"` in the
spec) says what that computer must offer (see Capabilities under Other
computers); `gibson-gen` asks before sending and refuses, exit 70, when it does
not. `caps` and `status --json` show that computer's limits, what is free now
and what it offers under `"slots"`, to pick a computer by. `attach` and `fetch` exit with the job's exit code (70
when it failed or was cancelled, with why); Ctrl+C in `attach` only stops
following, and it tells the `--from` to pick up at. Nothing is swept by age:
a job stays until it is fetched or removed (at most 100 are kept). Any paired
computer may list, follow, fetch, cancel or remove any job there. An older
Gibson there answers "does not know detached jobs yet (update it first)". One
from before several jobs could run side by side takes jobs as before, one at
a time, and leaves out `--needs` (`gibson-gen` says so). A job may also leave
a server running there when it ends (see Services under Other computers):
`status` lists it, and `stop-service` stops it.

### Language models across your computers

Point any program that speaks the OpenAI API at one address on this computer, and
Gibson sends each request to a paired computer that serves the model. Each
computer that has a GPU runs a server of its own (Ollama, llama-server, vLLM);
Gibson only relays to it over the ssh link it already has.

```ini
# on each computer with a model server (gibson.conf, then make reload)
llm-serve=true
llm-backend=http://127.0.0.1:11434   # the default: Ollama

# on the computer the programs run on
llm-api=true                          # llm-api-port=47617
```

```sh
export OPENAI_BASE_URL=http://127.0.0.1:47617/v1 OPENAI_API_KEY=unused
curl -s $OPENAI_BASE_URL/models                       # every model on every computer, once each
curl -N $OPENAI_BASE_URL/chat/completions -H 'Content-Type: application/json' \
  -d '{"model":"llama3.2","stream":true,"messages":[{"role":"user","content":"hi"}]}'
curl -s $OPENAI_BASE_URL/chat/completions -H 'X-Gibson-Node: studio' ...   # only on that computer
```

`/v1/chat/completions`, `/v1/completions` and `/v1/embeddings` go to a computer
serving the body's `model` (`llama3.2` and `llama3.2:latest` are the same), the
one with the fewest requests in flight; at most four at a time per computer,
more wait up to 30 seconds. A computer that cannot be reached before it says
anything is skipped for the next one; once the first byte has gone to your
program nothing is retried. Answers pass through byte for byte, so streaming
(`text/event-stream`) works, and a program that hangs up stops the generation
there. The errors are OpenAI's (`{"error":{"message","type","code"}}`): 404
`model_not_found`, 503 when every computer serving it is busy or gone.

What is exposed: the endpoint listens on 127.0.0.1 only and has no key, so any
program of any user on this computer can use it; it also refuses a request whose
`Host` is not this address or that carries an `Origin`, so a web page cannot
reach it, nor a rebound DNS name. A computer with `llm-serve=true` lets every
paired computer send its server the three POST paths and `GET /v1/models`, and
nothing else (not pulling or deleting models). Models are learned from the
server every 30 seconds and told to the paired computers (`LLMMODELS`); an
older Gibson ignores that, so update the computers that serve first. Each
request opens one ssh login to its computer, about a tenth of a second to
a second before the first token.

### Running a command on another computer from a terminal

`gibson-exec` (in `build/` after `make build`; `make install` does not install it
yet) runs a command on a paired computer that allows remote commands (see Run
commands there, under Other computers), with its output here and its exit code
as its own. Gibson must be running here with sharing on.

```sh
build/gibson-exec peers [--json]                       # paired computers, as gibson-gen lists them
build/gibson-exec --peer conan -T 'uptime; free -m'    # one command; -T without a terminal
build/gibson-exec --peer conan                         # an interactive shell there
build/gibson-exec --peer conan --cwd '~/git' -- git status  # quoted: ~ is their home
```

`--peer` is a computer's name (or just its user, `yuri` for "Yuri on fedora") or the start of its fingerprint. The arguments
are joined with spaces into one shell command line there, as with ssh. A
terminal is used when standard input is one (`-t` forces it, `-T` never), and
typed input goes over. Without one the command runs on pipes there, in a login
shell: what is piped in reaches it byte for byte, its end is the command's end
of input, and its standard error comes back on this one's, so binary streams
work (`tar czf - dir | build/gibson-exec --peer conan -T 'tar xzf - -C ~/in'`).
A computer from before pipes runs it in a terminal instead, and says so. It exits with the command's status, or 70 when it could
not run (not paired, offline, remote commands off there). Allowing remote
commands is per computer and one way: a computer that leaves it off runs
nothing for the others, even while it runs commands on them.

### Updating another computer from a terminal

Without the door menu (see Other computers), over SSH and without Git (as the user that runs the desktop there; it needs
`rsync` and the build dependencies):

```sh
make remote-update REMOTE=user@host DRY=1   # list what would be sent
make remote-update REMOTE=user@host         # send, build there, reload
```

The source goes to `~/git/gibson` there (`REMOTE_DIR=` changes it), the
previous binary is kept as `~/.local/bin/gibson-desktop.prev`, and a changed extension
is reported (it needs one logout there).

All of them at once, this computer included:

```sh
make update-all ARGS="--check"        # only look: how each computer would be updated, nothing changed
make update-all ARGS="--build-only"   # send and build everywhere, install and restart nothing (jobs are left alone)
make update-all                       # tests here, then update every computer; asks before restarting anything
```

The computers are the ones named after `ARGS=`, in `~/.config/gibson/fleet` (one `[user@]host[:sshport]` per line, `#`
for comments), in `hosts=` of `gibson.conf`, and every computer Gibson here is paired with. Each is looked at over ssh
first, so a desktop, a headless PC at home and a rented server need no different handling: where the source and the build
tools are, it runs the `remote-update` above; on a Linux computer with neither, and root or password-less sudo, it
sets it up (`vps-install.sh`); otherwise it says what is missing. Several are updated at once (`--jobs N`), the unit tests
run here first and nothing is sent if they fail, and at the end it waits for each updated computer to show online here.
Logs are in `~/.local/share/gibson/update-all/`. Gibson restarting stops the jobs attached to it (detached jobs keep
running), which is why it asks, and why `--build-only` exists: build now, finish with a plain `make update-all` when the
jobs are done. Updating needs ssh keys only (it never asks for a password), and for the computers to see each other
afterwards each must be able to ssh to the others.

Or through a paired computer's `run` worker (see Run code there), with no SSH:

```sh
gibson-update --peer Hunyuan             # send this source, build there, restart, report how it went
gibson-update --peer Hunyuan --no-wait   # start it there and return
```

It packs the source as the door's Update Gibson There does, leaving out
`build/`, every other `build-*` folder, `.git/` and `.cache/` (`--source DIR`
picks another tree) and sends it as a job, which starts the same installer
there detached so it outlives the restart. The build log streams here until
Gibson restarts there; `gibson-update` then waits for it to come back and
exits 0 when it was updated, 1 when the build failed (the log line says why)
and 70 when it could not start (offline, busy with another job, `run = off`,
`updates=off` there, or another update already running). It does not ask the
user there: with the `run` worker on, any paired computer can already run code
as you, which this only makes convenient. `updates=off` is honoured.

## Using it

On first run the world is filled with what is in `~/Desktop`, arranged as a
grid; after that it is yours. Objects are references: removing one from the
world never touches the file.

| | |
|---|---|
| W A S D | glide forward, left, back, right (walk, in walk mode) |
| Q E, Shift | turn left and right; hold Shift to go faster |
| Tab, Esc | walk around at eye level; back to the overview |
| Space, C | (walking) go up, go down |
| Left drag | on an object: move it; on the floor: orbit (look around, when walking) |
| Middle drag / wheel | pan / zoom |
| Shift+wheel | pan forward and back |
| Hover | lift the block and show what it is: size and date, address, or command status |
| Click / double-click | select / open (folders fly in, links open in the browser, commands run in a terminal) |
| Click the bare floor | deselect, and minimize the windows on this workspace, like clicking a wallpaper |
| Right-click the floor | Add File, Add Folder, Add Web Link, Add Command, Add Computer (with sharing on: a rented server, see Rented computers), Go to Folder, Let Figures Roam / Stop Figures Roaming, Use / Leave Low Power Mode, Show / Hide Window Pictures, Allow / Stop Browser Terminals, Allow / Stop Remote Commands (with sharing on), Refresh |
| Ctrl (held) | the roaming services and workers run home |
| Show Stocks | on the world's floor menu: an island past the river with S&P 500 and MSFT; Hide Stocks turns it off |
| Show Network Devices, Show Wi-Fi Networks | on the world's floor menu: what is around this computer on its network (see Your network); Hide turns each off |
| Right-click the stock island | 1 day, 3 days or 7 days; refresh every hour, every minute or every 5 seconds; Refresh now |
| Right-click an object | Open or Run, Edit or Rename Label, Remove from World, Copy Path/Address/Command, Show in Files |
| Drop files or links | from Files or a browser, onto the floor |
| Drop 3D models | `.stl`, `.obj`, `.glb` or `.gltf` onto the floor (or onto an object to change its look): an unassigned icon appears until you assign it |
| Breadcrumb on the floor | click a segment to jump back; "World" goes straight back to the world |
| Backspace / mouse back, the ↑ gateway | up one folder, past the pinned one through its real parents up to `/`, then back to the world |
| Ctrl+L | go to any folder by path (`~/x`, `/etc`, or a uri); Tab completes folder names, a file opens its folder with it selected |
| Enter, Delete, F2, F5 | open, remove (trash, in rooms), edit (rename, in rooms), refresh |
| Alt+Enter | fill the screen, when Gibson is in a window; Esc returns to that window |
| Ctrl+C, arrows, Esc | copy path, move selection, deselect |
| Ctrl+Shift+V | show or hide the windows' live pictures |

Launchers (`.desktop` files) show their app's icon on top.

A folder opened from the world shows its real path in the breadcrumb
(`World › Home › Projects`), and every room has a ↑ gateway at the start of
its grid leading one folder up. Inside a room (a folder you flew into) it works as before, with Rename, Move to
Trash and New Folder (Ctrl+Shift+N), plus Add to World to pin an entry, or the
whole folder, into the world.

A command can be anything you would type in a terminal, including aliases
from your shell's rc file (it runs in an interactive shell). The terminal stays
open after it ends, so you can read its output; press Enter to close it.

## Your network

Two views of what is around this computer, each off until you turn it on from
the floor's menu, remembered in `gibson.conf`. What they find stays on this
computer: none of it is sent to paired computers.

- **Show Network Devices** (`scan-devices=true`) reads the kernel's neighbour
  table every 30 seconds (`/proc/net/arp`; `GetIpNetTable2` on Windows). Every
  10 minutes it first sends one empty UDP datagram to the discard port (9) of
  each address on your subnet, 20 a second, which makes the kernel look each
  one up, so quiet devices land in the table too. That is all it sends: no
  ping, no port scan, and a subnet bigger than a /22 is not swept. Names come
  from reverse DNS (a router often knows its DHCP clients' names), else one
  mDNS question per device; makers from the MAC's prefix in hwdata's
  `oui.txt` (not on Windows). A phone that makes up its MAC per network shows
  as a "private address". Containers' and VMs' bridges are left out, and so
  are the other computers running Gibson, which have islands, with every
  address of theirs (each tells its interfaces, once when a computer starts
  watching it and again only when one changes; an older Gibson's other
  interfaces are known by sharing its name). A device not seen for an hour goes.
- A TV or cast device (a Google Nest, a Chromecast, a Google/Android TV) also
  says what it is, as it does to the Google Home app: its model (Sony's own
  page gives the exact one, "Sony BRAVIA KD-50X85J"), its software ("Cast
  3.72.446070, no update waiting · Sony API 5.7.0") and the name it has in
  Google Home, in its hover card. Asked once an hour, read only, and only of
  devices that look like one by their maker or name.
- **Audit Network for Exposure** (the floor's menu, while devices show) checks
  every device on the bank at once and names the ones that are exposed: a device
  with a red flag turns red until it is checked again, and a dialog lists them
  all with what to do. It is non-destructive — the same connect-and-read as
  Check This Device, never a login or a password — so it shows what is open,
  not whether a device is truly safe. The checks are data, not code: each is a
  JSON file in `data/audit/` (your own in `~/.config/gibson/audit/`), keyed on
  the CVE id with a CPE 2.3 name and an NVD-style version range, so the set grows
  by dropping a file in — see `data/audit/README.md`. A check can only read
  facts the standard way (a port, a banner, a version the device gives up without
  a login); it can never send a payload. From a terminal, `gibson-audit` does the
  same (`gibson-audit list` shows the loaded checks, `gibson-audit` runs them,
  `gibson-audit devices` lists what is on the network). Label your devices in
  `data/devices/*.json` (your own in `~/.config/gibson/devices/`) so a device
  that does not announce its model still gets one for the checks to match — see
  `data/devices/README.md`.
- **Check This Device** (right-click a device on the bank) tries 40 TCP ports
  of it from this computer, 16 at a time, each connection closed at once, and
  says what each open one is: expected for what the device looks like (casting
  on a Nest or a TV, a web page on the router), worth a look, or a red flag:
  ADB (5555, the usual way Android TVs and boxes are taken over), telnet,
  a proxy, IRC or a known backdoor port anywhere, and SSH, FTP or remote
  desktop on a TV, speaker or phone. It then reads what the risky ports offer,
  still without logging in: ADB that accepts a connection and asks for no
  authorization, a telnet login in the clear, a web page served with no sign of
  a login. A device with a red flag turns red on the bank until it is checked again. It cannot see what a device says to the
  internet (that goes through the router, not this computer) nor whether its
  software is up to date, so no red flag does not mean a device is clean.
- **Show Wi-Fi Networks** (`scan-wifi=true`) asks NetworkManager on Linux, or
  the WLAN API on Windows, for the networks the adapters see every 30 seconds,
  and asks them to look again every 2 minutes. Access points of one network
  count as one mast; hidden networks come last. Windows 11 24H2 and later list
  networks only for apps allowed Location (Settings, Privacy & security,
  Location): without it the one mast says so.

## Other computers

Run Gibson on two or more Linux computers on the same Wi-Fi or LAN and nothing
else needs setting up: each one appears as a smaller station pad in front of the river, with a door at its front edge.

- **Browse.** Double-click a door (the first time it logs in to the other
  computer with ssh, with your key, as the account Gibson runs as there: that
  is the whole of pairing, and `ssh user@host` has to work from here first, with
  its host key known)
  to fly into that computer's shared folder, `~/Public` by default. Open a file
  and it is fetched to a cache and opened; right-click a file for Save to My
  Public. Nothing on the other computer can be renamed, trashed or added to
  your world. Right-click its door or the floor of its room for Open in Files:
  the desktop's file manager opens that computer over SFTP at the root of its
  filesystem (everything that account can read); Gibson's room still shows only
  the shared folder.
- **Send.** Drop files or folders from Files onto a door, or anywhere in
  another computer's room. They arrive in `Received/<your name>/` in the
  other's shared folder (it is told with a notification), never over something
  already there. While files are
  dragged over, the door under the pointer lifts and glows green and says
  "Send 3 files"; one that cannot take them says why ("Pair first", "Cannot
  send now") and the cursor shows no drop. Drops to the same computer queue
  in the order they were made over one connection: its door shows the whole
  queue as one bar, "Sending 3 of 8 · photo.jpg", a small block for each
  drop waiting, and the hover card lists the names that are next. One
  notification says how it all went when the queue is empty; a drop that
  fails does not stop the ones behind it.
- **See how they are.** A paired computer's island shows its CPU prism, memory
  block, a video tank for each of its two biggest GPUs and its fullest disks live, but only while your window is showing, and a computer
  that is off, asleep or out of reach is shown grey with that said, with when
  it was last seen. Its floor says how busy and how hot its CPU is ("CPU 34%  ·
  62 °C", as your own pad does), and its prism glows with the heat; the
  temperature comes in 5 °C steps in a `CPUTEMP` frame of its own, so a computer
  with an older Gibson shows only the percentage until it is updated. Its door's
  panel is green, and glows, while it is online.
- **A model on its prism.** Right-click this computer's CPU prism and choose
  Set Model on the Prism… to stand a 3D model (`.glb`, `.gltf`, `.obj`, `.stl`)
  on top of it, or Plain Prism to take it off; `cpu-model=` in gibson.conf
  names it too. Paired computers show it on your island's prism: they learn
  which one (a `PRISMMODEL` control frame) and fetch its mesh once
  (`PRISMMESH`, the fitted mesh of at most 8000 triangles, never your file,
  checked against its SHA-256). On a paired computer with remote commands on,
  right-click its island for Set Model on Its Prism… (`SETPRISM`); it tells
  its user who set it.
- **Run commands there.** Off until you choose Allow Remote Commands on the
  floor's menu of the computer that should obey (it asks first, and takes
  effect at once; Stop Remote Commands turns it off), or set
  `remote-commands=true` there. Then any paired computer can run commands on it,
  in a live terminal on its own screen (streamed like ssh, with typed input and
  resizing; closing the terminal ends the command). Right-click a command and
  choose "Run on <computer>", drag it onto a door, or right-click its door or
  anything on its island (a figure too) for "Open Terminal There". Tick "Show to other computers" when editing a
  command and it stands as a monolith on your island, and in your room, where
  paired computers can double-click it to run it on their own side. From a
  terminal, `gibson-exec` does the same (see Run).
- **Update Gibson there.** Right-click a paired computer's door and choose
  Update Gibson There: this Gibson packs the source it was built from (found
  where `make install` ran, without its `build*` folders, `.git/` or `.cache/`,
  which keeps it under the 256 MiB an update may be), sends it over the paired link, and the other
  computer asks its user ("Update" or "Decline"), then builds it, keeps the
  old binary as `gibson-desktop.prev`, installs the new one and restarts on it, all in
  the background and logged in `~/.local/share/gibson/update/update.log`. It
  needs the build tools there (the Fedora `dnf` line above). On Windows it
  needs MSYS2's (the `pacman` line), keeps `gibson-desktop.prev.exe`, logs in
  `%LOCALAPPDATA%\gibson\update\update.log`, and `gibson-supervisor` restarts
  Gibson on the new build.
  While it builds, a red worker in a hard hat stands at work on that
  computer's pad, and on its island on the others' screens, with a bar
  sweeping over its head, until the installer's log says it is done or failed.
  Set `updates=auto` on a computer nobody sits at to skip the question, or
  `updates=off` to refuse. Like `remote-commands`, `auto` lets any paired
  computer run code (the build) as you. A changed GNOME extension still needs
  one logout there.
- **Generate assets there.** Off until you set `generate=true` and a worker
  (`gen-command=tm worker`, for trailer-machine) on the computer with the GPU.
  Then paired computers can send it jobs with `gibson-gen` (see Run): each one
  gets a folder of its own under `~/.cache/gibson/gen/` (removed when it ends,
  however it ends), runs `<gen-command> run <folder>` in your login shell for
  at most `gen-timeout` seconds, one job at a time unless you let it run more
  (`gen-jobs`, below), and the files it writes into `out/` (subfolders
  included) come back. A notification says what is being made, and for whom. Like
  `remote-commands`, this runs a program as you on their behalf: turn it on
  only on a machine whose paired computers you trust.
  **Detached jobs** (`gibson-gen start`, `gibson-run --detach`) are kept in
  `~/.cache/gibson/jobs/<id>/` instead: `job.json` (who sent it, its state,
  times, exit code), `spec.json`, `inputs/`, `out/` and `log` (the worker's
  stdout and stderr). Each runs under a small `/bin/sh` supervisor started in
  a session of its own and adopted by init, so quitting or updating Gibson
  leaves it running; the supervisor enforces `gen-timeout` itself and writes
  the exit code to `status`. Gibson follows its `log` for the progress,
  figures and notification, and starts the next one in line when it ends.
  When Gibson starts it reads the folder back: a job still running is
  followed again (its pid is checked against its start time, so a reused pid
  is not mistaken for it), one that ended meanwhile gets its exit code, one
  that died with no exit code (a reboot) is marked failed, and the line goes
  on in order.
  **Run code there.** `make install` turns this on: it sets `generate=true`,
  `gen-command=<bin>/gen-dispatch` and `gen-timeout=21600` in `gibson.conf`
  when they are not set yet, and leaves values you set alone. `make install
  GENERATE=off` skips it. It does not set `gen-jobs` or `[gen-resources]`: a
  computer runs one job at a time until you do (below). Restart Gibson
  afterwards (`make reload`).
  `gen-dispatch` has a built-in `run` worker that runs the code a job carries,
  in the job's folder. That is a remote command, so the `run` worker works only
  while remote commands are on there too (Allow Remote Commands, or
  `remote-commands=true`): with `generate=true` alone, paired computers can use
  only the workers listed in `gen-workers.ini`. Only what ssh lets in can send
  jobs, and `gibson-run` logs in as you with your keys. Send jobs from a terminal:

  ```sh
  gibson-run --peer Hunyuan -- nvidia-smi
  gibson-run --peer Hunyuan -c 'python3 inputs/train.py > out/log.txt' --input train.py --state lifter
  gibson-run --peer Hunyuan --detach -c 'python3 inputs/train.py' --input train.py --state lifter --needs gpu   # prints its id
  gibson-run --peer Hunyuan --attach <id> --out results/   # follow it, then get its files
  gibson-run --peer Hunyuan --fetch <id> --out results/    # only the files, once it ended
  ```

  How a job runs there:

  - The files sent with `--input` are in `inputs/`.
  - Whatever the job writes to `out/` (`$GIBSON_OUT`) comes back, along with
    `out/result.json`; files in subfolders of `out/` come back in the same
    subfolders (up to 8 deep; links are left out).
  - `--state NAME` gives the job `$GIBSON_STATE`, a folder there
    (`~/.cache/gibson/state/NAME`) that is kept between jobs, for checkpoints
    and data.
  - A `-c` script runs through `bash -lc`, so conda and nvm work as in a
    terminal.
  - The job's stderr streams back to you, and its exit code is
    `gibson-run`'s.
  - `out/result.json` says where the time went, under `"timings"`:
    `gen-dispatch` adds the run's (`started`, `ended`, `seconds`, `exit`, and
    `stages`, each `{name, started, seconds}`: a stage starts with a
    `PROGRESS` line whose message, up to its first word with a digit,
    differs from the one before, so `reseed 171/400` is in `reseed`), and
    `gibson-run` this end's under `"caller"` (`upload`, `queue` in line there,
    `run`, `follow`, `fetch`, in seconds; null when not seen). Neither
    replaces a `timings` the job wrote itself. `--timings` also says it in a
    line at the end: `queue 3m12s · upload 4s · run 2m31s (start 20s, fit
    1m40s, reseed 25s, polish 6s) · cpu 182% · gpu 63% · mem 3.1 GiB ·
    fetch 2s · total 5m49s`.
  - `timings.resources` says what the job used (Linux): its processes' CPU
    (% of one core, the mean exact) and resident memory, the computer's CPU
    and free memory, each GPU's busy share and memory (the whole card's),
    over the run and per stage, sampled every 5 s
    (`GEN_DISPATCH_SAMPLE_S`, 0 for none) by `gen-dispatch` while it waits
    for the job. A sample reads only the job's processes (under 1 ms); NVIDIA
    cards are read by one `nvidia-smi -l` left running. Its cost is in
    `resources.overhead`: about 0.01% of a core at 5 s.

  Project workers go in `~/.config/gibson/gen-workers.ini`, beside `run`:

  ```ini
  [workers]
  tm = node ~/git/trailer-machine/packages/cli/bin/tm.ts worker
  moddern = python3 ~/git/moddern/tools/gibson-worker/worker.py

  [dispatch]
  default = tm      # jobs that name no worker (none listed: run)
  run = off         # to refuse code that comes with the job
  ```

  A job goes to the worker its `spec.json` names in `"worker"`. `caps` prints
  the default worker's caps with every worker's under `"workers"`; `run`'s
  includes this computer's GPUs.

  **Several jobs at once.** By default a computer runs one job at a time
  (attached and detached together) and the rest wait their turn. To keep it
  busier, say in its `gibson.conf` how many may run at once and how many
  slots each resource has (names are yours to choose):

  ```ini
  [gibson]
  gen-jobs=3        # jobs at once, in all

  [gen-resources]
  gpu=1             # one GPU job at a time
  cpu=2             # two CPU-heavy jobs at a time
  ```

  A job takes one slot of each resource it names (`gibson-gen run|start
  --needs gpu`, `gibson-run --needs gpu`, or `"needs": "gpu"` /
  `["gpu", "cpu"]` in its `spec.json`; they add up). A job that names nothing
  needs `cpu`; one that names something needs only that, so a GPU training
  that also loads the cores says `--needs gpu --needs cpu`. A resource not
  listed is bounded only by `gen-jobs`; `0` refuses the jobs that need it.
  With the lines above, a GPU training and two CPU jobs run side by side, and
  a second GPU job waits for the GPU while CPU jobs go on.
  Who starts: the line is walked in the order jobs came, and each one starts
  when `gen-jobs` has room and every resource it needs has a slot free that no
  job ahead of it in line is waiting for. So a job that fits goes past one
  that does not (a CPU job past a GPU job waiting for the GPU), but never by
  taking what that one waits for: each waiting job claims one slot of
  everything it needs. The one passed is not starved: what it waits for is
  held only by jobs already running, and when one of those ends it frees a
  `gen-jobs` slot too, which the oldest waiting job is offered first. The
  price is that a claimed slot can stay empty while its job waits for
  something else (a GPU+CPU job waiting for the GPU keeps one CPU slot back).
  The worker learns its slots from `GIBSON_NEEDS=cpu,gpu` and
  `GIBSON_SLOTS=cpu:0/2,gpu:1/2` (slot/limit) in its environment;
  `gen-dispatch`'s `run` worker gives a job in gpu slot N the Nth GPU
  (`CUDA_VISIBLE_DEVICES`, `HIP_VISIBLE_DEVICES`) when `gpu` is above 1 and
  the computer has several (a processor's integrated graphics, under a quarter of the biggest card's memory, is not counted: with one real GPU, two GPU jobs share it), unless the job chose one itself. Two jobs that
  name the same `--state` may now run at once.
  `caps` and `status --json` show the limits and what a job sent now could
  take under `"slots"`; `jobs` says what each job needs. A job that was
  already waiting or running when Gibson was updated to this version said
  nothing about what it needs: it is taken to need every resource with a
  limit, so it runs alone as before (put `"needs": "gpu"` in its
  `~/.cache/gibson/jobs/<id>/job.json` and restart Gibson to change that).
  A computer with an older Gibson runs one job at a time and ignores what jobs
  need, and the newer ones see it that way.

  **Capabilities.** What a computer *offers* a job is said apart from its
  slots: a ComfyUI with a model, a Hunyuan3D paint, a vision server, a Blender.
  List them in its `gibson.conf`, one name each with what it is and which
  version, or a route for a program to use (`{host}` is left as it is, for
  that program to fill in with the computer's address):

  ```ini
  [gen-capabilities]
  comfyui-qwen-image = ComfyUI 0.44, Qwen-Image 2.1 int8, http://127.0.0.1:8188
  hunyuan3d-paint = Hunyuan3D-2 shape and paint (CUDA), state clay-i23d
  strata-vision = openai:qwen36-35b-a3b@http://{host}:8080/v1
  blender = Blender 5.3
  ```

  Names follow the resource rules (1-32 of a-z, 0-9, dot, dash, underscore,
  case folded; a bad one is ignored with a warning); the text is yours, read
  as written, at most 256 bytes. A job says what it requires with
  `gibson-gen run|start --requires comfyui-qwen-image`, `gibson-run --requires
  ...` (repeatable) or `"requires": "blender"` / `["a", "b"]` in its
  `spec.json` (they add up; 8 at most). Unlike `--needs`, a requirement takes
  no slot: a job may give both (`--requires comfyui-qwen-image --needs gpu`).
  A computer refuses a job that requires something it does not offer, at once
  and whoever sent it ("That computer does not offer comfyui-qwen-image; it
  offers: blender, strata-vision.", exit 70); `gibson-gen` asks first and does
  not send it. `--peer auto` picks only among the computers online that offer
  all of it, the idlest first as usual. `gibson-gen offers [--json]` shows, in
  one call, every paired computer online with its address, what it offers and
  its free slots now (the same questions `--peer auto` asks), which is what a
  program reads to fill in `{host}` or pick an idle server. They also show
  under `"slots"` in `caps` and `status --json` (`"capabilities": {}` when it
  offers none). A computer with an older Gibson reports no capabilities and
  never gets a job that requires one; it takes the others as before.
  **Found by looking.** Blender needs no line: Gibson offers `blender` when it
  is on `PATH` or in `~/.local/bin`. Nothing runs in the background. A question
  about what is offered looks again when the last look is over 60 seconds old,
  and its version is asked only when the program changed. A `blender` line in
  `gibson.conf` wins over what is found.

  Unlike the rest of `gibson.conf`, the list needs no restart: Gibson reads the
  file again each time a job, `status` or `caps` asks what it offers (it parses
  it only when its text changed), so the next question after an edit sees the
  new set. A job on that computer can update it itself (`gibson-run --peer
  studio -c 'python3 detect_caps.py'` rewriting its `[gen-capabilities]`), and
  `offers` shows the result at once. A file caught half written keeps the
  last set until it reads again; a bad entry is warned of once per change.

  **Progress.** A worker reports progress with stderr lines
  `PROGRESS <0..1> <message>`, for example `PROGRESS 0.42 step 25000/60000`.
  The computer running the job keeps the latest one and its last 20 log lines:

  - `gibson-gen status --peer Hunyuan` shows them from any paired computer:
    `lifter for laptop: 42% · step 25000/60000 · running 12m, about 16m left`,
    one such line per job when it runs several (after "Running 2 of 3 jobs ·
    gpu 1 of 1 · cpu 1 of 2"). `--json` gives the same for scripts: the job
    that has run longest at the top as before, every one under `"jobs"`.
  - The notification "Generating X for Y" updates in place with the
    percentage, and says how the job ended; each job running has its own.
    This needs the extension from this version: log in again once after
    installing.
  - Paired computers whose window shows this one see "Generating 42% · X" on
    its door ("Generating 2 jobs" when it runs several), a bar for the
    progress (of them all), and the message and time left on hover (with "2
    more waiting" when detached jobs wait behind it), for each job.
    Older Gibsons ignore that frame, and show only the first of several jobs.
  - A detached job does all of this like an attached one, also when Gibson
    picks it up again after a restart.

  **Services.** A job may start a server that runs on in the background
  (`strata launch` starts a model server and returns) and end; the job is
  then gone from the list, as any finished job is. It tells Gibson what it
  left running with a stderr line, anywhere in its output:

  ```
  SERVICE <name> <port> [needs=gpu,...] [stop=<command>]
  ```

  for example `SERVICE strata 8080 needs=gpu stop=strata stop`. `<name>`
  follows the resource rules (1-32 of `a-z 0-9 . - _`), `<port>` is the TCP
  port it serves on, `needs` what it holds while it serves, and `stop=` takes
  the rest of the line: a command to run in your login shell to stop it. A line,
  not a spec field, because only the job knows the port once its server has
  started (it may have picked a free one). From then on Gibson knows the
  service by its port, not by a job:

  - It tries `127.0.0.1:<port>` every 3 seconds. A service is "starting" until
    the port answers and "up" while it does. One that stops answering for 15
    seconds is dropped (a restart in between does not lose it), and so is one
    that never answers within 10 minutes of being declared; the log says so.
  - While it is kept it holds the slots it needs, as a running job would: with
    `needs=gpu` the GPU counts as used, so GPU jobs wait (an attached one is
    refused), `--peer auto --needs gpu` goes elsewhere, and the figures show one
    free GPU slot fewer. It is no job: it does not count against `gen-jobs`.
    While the job that declared it still runs, the job holds them; when the
    job ends they pass to the service (the same GPU slot, under `GIBSON_SLOTS`).
  - `gibson-gen status --peer studio` lists each one ("Service strata on port
    8080: up 2h · gpu · from strata launch"); `status --json` and `caps` give
    them under `"slots"` as `"services": [{"name", "port", "state" (up,
    starting or down), "needs", "slots", "job", "label", "stop" (whether it
    has a stop command), "since" (seconds in that state), "llm"}]`, and
    `offers` shows them under each computer. With `llm-serve=true` and an
    `llm-backend` on this computer, the service on that port is the server
    llm-serve relays to: `"llm": true`, and "llm-serve's backend" in the line.
  - `gibson-gen stop-service --peer studio strata` runs its stop command there,
    as you, in your home folder (at most 2 minutes; the log says who asked),
    prints what it printed and exits with its exit code. One declared without
    `stop=` says so. The service stays listed until its port stops answering.
  - Declaring a name again replaces it. They are kept in
    `~/.cache/gibson/jobs/services.jsonl`, so they survive Gibson restarting:
    their ports are tried again when it starts. At most 16 are kept.

  Older Gibsons pass the line on as any other log line and keep nothing, and
  older readers of `status --json` ignore `"services"`. A computer with
  detached jobs off (no jobs folder) keeps no services.

  **Worker figures.** A computer's jobs stand as little workers in hard
  hats with a plus on the front (`data/icons/workers/figure/figure.ini`): on a paired
  computer's island (toward the front left), and in front of your own pad
  for this computer's. There is
  one figure per running job, then one per free job slot (`gen-jobs` less
  the jobs running; one for a computer that sets no limit, or runs an older
  Gibson), so you can see both how busy it is and how much room is left. At
  most four stand; "+2" counts the rest.

  - **Colors are worker types.** The default worker (`gen-dispatch`'s built-in
    `run`) is yellow with a green plus. An update being installed is red.
    Every other worker has a hue of its own (cyan, magenta, blue or pink,
    picked by its name, the same on every computer) with a dark plus,
    and its name under the figure. Free slots are yellow, since any job may
    land there.
  - **Violet is the GPU.** A job that holds a GPU slot (`--needs gpu`), of any
    worker, is violet with a dark plus, and so is each free GPU slot
    (`[gen-resources] gpu`, first among the free ones; its title says "free
    GPU slot"). A computer with an older Gibson does not say which jobs are on
    its GPU, so its figures keep their worker's color.
  - **A job:** the worker stands and bobs, with its own bar and "42%" over
    its head; its title is the job's label. A job that reports no progress
    still has its bar, with a short glowing piece sweeping along it.
  - **A free slot:** only its hat, lying on the floor. Point at a hat and its
    worker pops up from under it; it goes back when the pointer leaves. While
    figures roam, free workers stand and walk about their pad instead.
  - **Not ready:** a free slot's hat is greyed out when the default worker's
    `caps` failed. Hover to see why.
  - **Computer away:** the hats are grey like the rest of that island.

  Hovering a job's figure shows its progress and time left, what its worker
  makes, and, on your own, the job's last log lines; when jobs wait and no
  slot is free it says "Waiting: Hunyuan runs one job at a time". A free
  slot says whether it is ready (and how many jobs wait for what they need)
  and lists the workers. Right-click a figure for its menu:

  - **Stop the Job** on your own job's figure: that job only, not the ones
    running beside it. The asking computer is told "Stopped by that
    computer's user." (a detached job is cancelled with that reason, its
    files kept).
  - **Show the Job's Log** on another computer's figure (`gibson-gen status`,
    refreshed in a terminal).
  - **Update Gibson Through This Worker** on another computer's `run` figure
    (`gibson-update` in a terminal).
  - **Open Terminal There** on another computer's figure, as on its door.

  Double-click a figure to open its computer's door. Gibson asks
  `<gen-command> workers` for the list when it starts, and again at most
  every 10 minutes when a computer starts watching. Each worker is one line,
  tab-separated: name, `1` or `0` for ready, why not, and kinds. `gen-dispatch`
  answers that from every worker's `caps`, and starts each job with a
  `WORKER <name>` stderr line so its figure takes that worker's color (until
  it says, the first worker listed stands for it). A gen-command without
  `workers` counts as one worker named after its program. Older Gibsons send
  no list, so they show no figures; nor does a computer with `generate=false`,
  but for the red worker of an update it is installing.
- **Right-click a door** for Pair and Open, Scan for Vulnerabilities, Forget This
  Computer or Never Allow This Computer. Scan for Vulnerabilities tries the same
  ports and exposure checks as Check This Device, against the address that
  computer was heard at, and reports what is open. It never logs in.

How it behaves: every Gibson sends one small UDP broadcast of about 100 bytes
when it starts (three, in the first three seconds, so others see it at once),
then one every 30 seconds or so, and one more when it goes to sleep or quits so
the others grey its door at once instead of waiting. A computer that hears a
newcomer answers it once, directly. Paired computers keep one ssh connection
between them, used only for a goodbye, a change in the shared folder and the
stats; stats are sent only when a number has moved two visible steps (CPU 10
points, memory and disks 2%), at most every two seconds, and only to a computer that
has its window showing. Files go over short-lived ssh connections. Idle, that
is a few hundred bytes a minute for the beacons plus the connection's
keepalive.

What is exposed: only the shared folder (`share=`, listing and reading, with no
following of links out of it), to computers you have paired; and, with
`remote-commands=true`, the ability to run anything as you (verb `EXEC`, a
pty over an ssh connection; the list of shared commands is verb `CMDS`) and to
set the model on your CPU prism (`SETPRISM`); the mesh of the model shown there
(`PRISMMESH`, that one alone); and,
with `generate=true`, running the worker on the jobs they send (verbs `GEN`,
`GENSTART` and `GENCAPS`) and listing, following, fetching, cancelling and
removing the detached ones (`GENSTATUS`, `GENJOBS`, `GENATTACH`, `GENFETCH`,
`GENCANCEL`, `GENREMOVE`), and stopping the services jobs left running (`GENSTOPSERVICE`). Leave them off unless you trust every paired computer. On this
computer, programs of yours can ask the running Gibson who is paired over
`$XDG_RUNTIME_DIR/gibson/api.sock` (only you can open it; it answers `PEERS`
and nothing else; the keys never leave their files). There is no port of
Gibson's, no certificate and no code: a computer is reached by logging in to
it with ssh, as the user that runs Gibson there, and what ssh lets in is
trusted (`~/.ssh/authorized_keys` there, and `known_hosts` here; ssh runs with
`BatchMode`, so it never stops to ask a question, and says in the door's alert what
it needs, such as `ssh user@host` once). On the other end sshd runs
`gibson-attach --stdio`, which joins the login to a unix socket only that
user can open (`$XDG_RUNTIME_DIR/gibson/share.sock`), and the two Gibsons
say which computers they are (a random id kept in `~/.local/share/gibson/identity/id`,
which tells computers apart and proves nothing). The ssh port and the account
travel in the beacon, so double-clicking a door logs in to the right place; set
`GIBSON_SSH` (words, split at spaces, such as `ssh -i ~/.ssh/vps`) to change how
ssh is run. A computer that logs in and opens a link is kept as paired by
the one it logged in to; who is paired is kept in `~/.config/gibson/peers.ini`,
a paired computer keeps the name it was paired under, and while its link is up no
beacon can move its address (anyone can broadcast a beacon with any id in it).
Anything received, fetched
or saved from another computer carries its mark (`user.gibson.from`) and is
shown as a plain file: a `.desktop` launcher or a script is opened as text,
never run, and a program or package (an executable, an AppImage, a `.jar`, an
installer…) is not opened at all. Each update that arrives is kept under a name
of its own, and a later one removes the earlier, so "Update" on a prompt builds
the archive it asked about or nothing. The beacons are the one thing Gibson sends by itself (UDP 47615); everything
else goes over ssh, so what a firewall has to allow between the computers is
ssh. A computer whose beacon is heard but cannot be logged in to is shown as
"heard, but ssh cannot log in" (a key, a host key, a firewall or sshd off; the log says which).

To turn it all off set `sharing=false`: nothing is sent, opened or listened on.
The shell extension's notifications (the pairing request, files arriving) need
the extension of this version, which is picked up after logging out and in;
until then a window appears instead.

## On a weak computer

Use Low Power Mode on the floor's menu (`low-power=true`) on a computer that
struggles with Gibson, for example one with no GPU, where Mesa draws every frame
on the CPU. It takes effect at once and is remembered:

- Frames are drawn without multisampling at three quarters of the window's
  size, stretched to fit, and every animation beats two to four times slower.
- Figures stop roaming and the window pictures stop (each can be turned back
  on from the menu).
- The services, and the world's files, folders and links, are left out, with
  the "World" heading and the empty-floor hint: only the live landscape and
  the other computers remain, seen from above this computer's pad. Folders you
  open still show their files.

Leave Low Power Mode brings the files, services and full drawing back; roaming
and window pictures come back from their own menu items. On a computer you cannot easily sit
at, set it once in `gibson.conf` (with `updates=auto`, so updates install
without anyone there) and restart Gibson.

## Terminals in a browser

Right-click the floor and choose "Allow Browser Terminals…" (or set `web-terminals=true`;
`tmux` must be installed) to see and type into the terminals of
the commands Gibson runs here from a browser or phone on the same network, with
nothing to install on that device.

- Commands then run inside a private tmux server (`tmux -L gibson`, one session per
  command, still in its own systemd scope, so the gauges work as before). The
  terminal window you see is a tmux client: you and the browser share one screen,
  and closing the window only detaches, so the command keeps running (stop it from
  Gibson, or `tmux -L gibson kill-session -t <name>`).
- Turning it on from the menu shows a dialog with the address and an 8-digit PIN (at startup
  nothing is shown), and both are kept in `$XDG_RUNTIME_DIR/gibson/web-terminals.txt` (readable only by
  you). "Stop Browser Terminals" in the same menu turns it off. Open `https://<address>:47616` (`web-port`), enter the PIN, pick a command and
  type. The phone page has Esc, Tab, Ctrl and arrow buttons.
- The page is served over https only, so the PIN, the session cookie and everything typed are
  encrypted on the network; an `http://` address is sent on to the `https://` one, and nothing
  else is answered without TLS. The certificate is this computer's own (made once, in
  `~/.local/share/gibson/web-identity/`, apart from the pairing identity), so the browser warns
  about it the first time. Accept it only if the SHA-256 fingerprint the browser shows (in the
  certificate's details) matches the one in Gibson's dialog, QR window and `web-terminals.txt`;
  after that the browser remembers it. The login cookie is `__Host-`, `Secure`, `HttpOnly`,
  `SameSite=Strict` and lasts 30 days (so a phone can close the browser and come back without a
  new PIN while Gibson is still on); no other site may frame the page.
- "New terminal" on the page starts your login shell (`$SHELL -l`, in your home folder) in a new
  tmux session (`gibson-cmd-web-…`) and opens it. It stays in the list until you `exit` it,
  so you can leave it and come back. The Home tab, or the browser's Back, returns to the list.
- While it is on, a tech well (a tube of stone around a glowing shaft) stands at the front right of
  this computer's pad. Hover it for the address; click it for a window with a QR code that a
  phone scans to open the page already signed in (the PIN rides after a `#`, which the page
  reads and removes). "Show Browser Terminals QR Code…" in the floor menu does the same, and so
  does the top bar's. Without any window, `gibson-desktop --web-qr` draws the code in the terminal (with
  the address and PIN), and `gibson-desktop --web-qr=FILE.png` writes it as a picture. The sign-in link
  it holds is kept in `web-terminals.txt` too, while they are on.
- Away from this network, use [Tailscale](https://tailscale.com) on this computer and the phone
  (nothing to open on the router). With `tailscale` installed, the top bar has "Show Tailscale
  QR Code…", which signs in through this computer's Tailscale address;
  `gibson-desktop --web-qr --web-qr-host=ADDRESS` does it from a terminal.
- With the desktop off (headless only), the service serves the page instead: the same
  terminals, computers and files, without the live pictures of terminal windows. The PIN and
  the phones signed in are the same in both.
- `gibson-desktop --web-terminals=on` (or `off`) turns them on or off from a terminal: in the running
  desktop at once, as its menu does, or else from the desktop's next start.
- Paired computers learn the port (a `WEBPORT` control frame, like `PORTNAMES`: older Gibsons
  ignore it), so right-clicking a door of a computer that serves terminals offers "Open
  Terminals in Browser", which opens its page; type the PIN shown on that computer.
- The first page lists this computer and the paired ones, with CPU, memory, GPUs, disks, and
  generation slots (jobs at once, and GPU slots). On a paired computer that is online, Browse
  files opens that computer's filesystem over SFTP as the same login Gibson uses (the root of
  the disk, not only the shared folder); Gibson's own room through the door still shows only
  the share. Terminal windows you opened yourself fill the
  rest of the page as live pictures (JPEG, up to 2000 px; about 4 a second while someone looks at
  one, about once a second for the grid; nothing is captured when nobody does). Tap a picture for
  a larger view. Only windows of terminal apps are offered, never other windows. While it is
  captured, GNOME shows its screen-sharing indicator. You cannot type there or copy text: only
  commands run from Gibson are in tmux and can be typed into. Tabs along the top start with Home
  (peers, terminals and window pictures); generation jobs on those computers follow as tabs.
  The Jobs page lists every job by computer, active above the queue, each with a progress bar;
  tap one for its detail and, on this computer's own job, the last log lines. With the page
  turned sideways (and wide enough) the chosen job's detail sits beside the windows.
- Only commands started by Gibson with this on can be mirrored. Terminals you opened
  yourself, or commands started before the setting, cannot: tmux has to hold them.
- If the phone times out while the PC is fine, the phone's browser probably lacks permission
  to reach local addresses: allow **Local Network** (iPhone: Settings → Privacy & Security →
  Local Network) or **Nearby devices** (Android: the browser's Permissions) for it.
- **This is a shell as you, on your network.** The page is https only; use it on a network
  you trust. Anyone with the PIN (or the 30-day cookie) can type as you on this computer and
  read files on paired computers as those SSH logins. Wrong PINs are limited (5 per address,
  20 in all, per 5 minutes), the login cookie is `HttpOnly`, `SameSite=Strict` and lasts 30 days,
  the WebSocket requires a matching `Origin`, and only `gibson-cmd-*` sessions can be attached.
  The PIN, the QR code's key and the signed-in phones are kept in
  `~/.local/share/gibson/web-identity/auth` (readable only by you), so they are the same whether the
  desktop or the service serves the page, and after a restart. Turning the browser terminals off
  discards them: on again, there is a new PIN and every phone is signed out. If a firewall blocks
  the port, open it (for firewalld: `sudo firewall-cmd --add-port=47616/tcp`).

## Configuration

`~/.config/gibson/gibson.conf`:

```ini
[gibson]
root=~/Desktop                   # what seeds the world on first run
show-hidden=false
max-items=2000
telemetry=true                   # the live sky, obelisk, circuits, river and wall
window-previews=true             # live pictures of the open windows above their buildings
figures-roam=true                # services and workers wander the scene (Ctrl sends them home)
low-power=false                  # for a weak computer (see On a weak computer); turns roaming and pictures off unless set
terminal=ptyxis --               # runs commands; default: the first of ptyxis, gnome-terminal, kgx, konsole found
world=~/.config/gibson/world.ini # the placed objects
models=~/.local/share/gibson/models # cached 3D looks
cpu-model=                       # a model on the CPU prism, shown to paired computers: a file (~/robot.glb) or the key it was saved as
sharing=true                     # the doors to other computers running Gibson
share=~/Public                   # the folder other computers can browse and send into
scan-devices=false               # the devices on the local network on the near bank (see Your network)
scan-wifi=false                  # the Wi-Fi networks in range at the near bank's water edge
remote-commands=false            # let paired computers run commands here (full access as you)
web-terminals=false              # commands run in tmux and a browser on the network, with a PIN, can use their terminals
web-port=47616                   # the port of that page
updates=ask                      # a paired computer sends a new Gibson: ask, auto (build it without asking) or off
generate=false                   # let paired computers run jobs here (runs gen-command as you); make install sets it to true
gen-command=                     # the worker those jobs run (make install: gen-dispatch); through your login shell
gen-timeout=3600                 # seconds before a job is stopped
gen-jobs=1                       # jobs at once, attached and detached together (see Several jobs at once)
llm-api=false                    # an OpenAI-compatible endpoint on 127.0.0.1 that sends each request to a paired computer serving the model
llm-api-port=47617               # its port
llm-serve=false                  # let paired computers use this computer's language model server
llm-backend=http://127.0.0.1:11434  # that server: Ollama, llama-server, vLLM (plain http)
llm-streams=4                    # requests it takes at once (1 to 16)

[gen-resources]                  # slots per resource a job may need (--needs); none listed: only gen-jobs bounds them
gpu=1
cpu=2                            # a job that names nothing needs cpu; 0 refuses the jobs that need it

[gen-capabilities]               # what this computer offers a job (--requires); see Capabilities
blender=Blender 5.3              # a name, and what it is and which version (at most 256 bytes)
```

`world.ini` is plain text, one `[object N]` group per object (type, name,
target, command, cwd, model, x, z), and can be edited by hand while Gibson is not
running.

The light/dark look follows GNOME's style setting.
