# gibson
A 3D file manager inspired by the best hacker movie ever

Gibson turns your desktop background into a small 3D world: every file in
`~/Desktop` is a soft rounded block (taller for bigger files, colored by
kind), folders are slabs you can fly into, and images show their thumbnail on
top.

It is built to be left running forever: native C++, OpenGL and GTK 4 on
Wayland, no browser and no scripting runtime. It draws only when something
changes (zero frames, zero wakeups while idle), renders a frame in well under
a millisecond on an integrated GPU, and never touches a discrete one.

## How it works

```
GNOME Shell extension
  launches gibson through Meta.WaylandClient, makes its window the desktop
  (below everything, all workspaces, not in alt-tab), restarts it if it exits,
  and pauses it while a maximized/fullscreen window or the lock screen covers it

gibson (C++20, GTK 4, one process)
  GtkGLArea ── instanced OpenGL: floor, contact shadows, blocks, thumbnails, text
  Gio        ── listing (worker thread), monitoring, open, trash, rename, new folder
  Pango      ── file names and breadcrumb, rasterized into one atlas off the main thread
  GTK        ── context menu (popover), rename/new-folder dialog, hover card
```

## Build

Fedora:

```sh
sudo dnf install gtk4-devel libepoxy-devel pango-devel gdk-pixbuf2-devel cmake ninja-build gcc-c++
make deps-check
make build
```

## Run

```sh
make dev                              # in a normal window
make dev ARGS=--root=$HOME/Downloads  # another folder
make install                          # binary + GNOME extension
```

After the first `make install`, log out and back in once (GNOME Wayland only
loads new extensions at login), then:

```sh
gnome-extensions enable gibson@yuripourre.github.com
```

The extension starts Gibson as your desktop from then on. Its output goes to
the journal: `journalctl --user -t gibson -f`. Remove it with `make uninstall`.

## Using it

| | |
|---|---|
| Left drag / middle drag / wheel | orbit / pan / zoom |
| Hover | lift the block and show name, size and date |
| Click / double-click | select / open (folders fly in, launchers run their app) |
| Right-click | Open, Rename, Move to Trash, Copy Path, Show in Files; on the floor: New Folder, Open in Files, Up, Refresh |
| Breadcrumb on the floor | click a segment to jump back |
| Backspace / mouse back | up one folder |
| Enter, Delete, F2, F5 | open, trash, rename, refresh |
| Ctrl+Shift+N, Ctrl+C, arrows, Esc | new folder, copy path, move selection, deselect |

## Configuration

`~/.config/gibson/gibson.conf`:

```ini
[gibson]
root=~/Desktop
show-hidden=false
max-items=2000
```

The light/dark look follows GNOME's style setting.
