# Gibson build & install. `make dev` runs the desktop in a window; `make install` puts
# the programs in place: gibson, the service (a systemd user service: sharing, peers,
# jobs, updates), gibson-desktop, the desktop that attaches to it, and the GNOME
# extension (which launches the desktop); `make reload` installs and restarts both on
# the new build, no logout.
# On Windows (MSYS2) gibson-supervisor does the extension's part: `make install`
# makes it start Gibson as the desktop at login, and starts it now.
# On a computer with no screen, `make install -- --headless` installs gibson
# as a systemd user service instead (the same as `make install-headless`; see README,
# Headless) and builds only the programs that need no display. GNU make reads a bare
# `--headless` as an option of its own, so the `--` is required. On macOS (Homebrew)
# only the headless programs build, and that install makes it a launchd agent.

BUILD_DIR  ?= build
BUILD_TYPE ?= Release
PREFIX     ?= $(HOME)/.local
# The tests are built for `make test` only: what is installed (and what an update builds) leaves them out.
TESTS      ?= OFF
# PREBUILT=1 installs the programs already in BUILD_DIR without building them
# (vps-install.sh builds a server's on this computer and sends them).
PREBUILT   ?=
BIN_DIR     = $(PREFIX)/bin
EXT_UUID    = gibson@supergamebuilder.com
EXT_DIR     = $(HOME)/.local/share/gnome-shell/extensions/$(EXT_UUID)
# HEADLESS=ON builds only what needs no display (gibson, gibson-gen, gibson-exec,
# gibson-attach), with no GTK, GL or PipeWire. It is on by itself where GTK 4 is missing,
# so an update sent to a server builds there; HEADLESS=OFF insists on the desktop.
UNAME_S    := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
HEADLESS   := ON
# Homebrew keeps OpenSSL out of the default paths (keg-only): pkg-config is told where.
BREW_OPENSSL := $(shell brew --prefix openssl@3 2>/dev/null)
ifneq ($(BREW_OPENSSL),)
export PKG_CONFIG_PATH := $(BREW_OPENSSL)/lib/pkgconfig$(if $(PKG_CONFIG_PATH),:$(PKG_CONFIG_PATH))
endif
endif
ifeq ($(origin HEADLESS),undefined)
HEADLESS   := $(shell pkg-config --exists gtk4 2>/dev/null || echo ON)
endif
# `make install -- --headless`, and `make -- --headless` alone: the service
# install, built with no display even where GTK 4 is installed. Beside another
# goal the flag is only a marker. A HEADLESS= on the command line still wins.
HEADLESS_FLAG := $(filter --headless,$(MAKECMDGOALS))
ifeq ($(HEADLESS_FLAG),)
HEADLESS_INSTALL :=
else ifeq ($(filter-out install --headless,$(MAKECMDGOALS)),)
HEADLESS_INSTALL := yes
else
HEADLESS_INSTALL :=
endif
ifneq ($(HEADLESS_INSTALL),)
HEADLESS   := ON
endif
HEADLESS_ON = $(filter ON on 1 yes YES true TRUE,$(HEADLESS))
CMAKE_HEADLESS = -DGIBSON_HEADLESS=$(if $(HEADLESS_ON),ON,OFF)
UNIT_NAME   = gibson.service
UNIT_DIR    = $(HOME)/.config/systemd/user
# Where a user unit goes when ~/.config/systemd/user is not this user's to write (as ShellBridge does).
UNIT_DIR_DATA = $(HOME)/.local/share/systemd/user
# macOS: the launchd agent in place of the unit.
AGENT_LABEL = com.supergamebuilder.Gibson
AGENT_FILE  = $(HOME)/Library/LaunchAgents/$(AGENT_LABEL).plist
AGENT_LOG   = $(HOME)/Library/Logs/gibson.log
# The launchd domain: the login session's, or the user's own over SSH with nobody logged in.
AGENT_DOMAIN = $$(launchctl print gui/$$(id -u) >/dev/null 2>&1 && echo gui/$$(id -u) || echo user/$$(id -u))

.PHONY: all deps-check configure build test test-slow test-asan dev install install-files install-unit install-headless --headless reload remote-update update-all vps-install lint help macos-cross rpi-cross live uninstall clean

all: build

# `make help`: what the targets are for.
help:
	@echo "build, test, test-slow (VMs), test-asan, dev, install, reload, remote-update, update-all, vps-install, lint, clean"
	@echo "Targets and what they need are described in README.md (Building, Updating, Tests)."

# Syntax-checks every shell script, and runs shellcheck over them when it is installed.
lint:
	@files=`ls scripts/*.sh scripts/gibson-run scripts/gen-dispatch 2>/dev/null; find tests -name '*.sh'; echo install.sh`; \
	for f in $$files; do [ -f "$$f" ] || continue; head -1 "$$f" | grep -q 'bash\|sh$$' || continue; \
		bash -n "$$f" || exit 1; done; echo "bash -n: ok"; \
	if command -v shellcheck >/dev/null 2>&1; then shellcheck -x $$files; else echo "shellcheck is not installed: only the syntax was checked"; fi

# MSYS2 (MINGW/MSYS) is the Windows build. gio-unix and PipeWire stay on Linux.
deps-check:
	@os=`uname -s`; missing=""; \
	if [ "$$os" = Darwin ]; then \
		pkgs="glib-2.0 gio-2.0 gio-unix-2.0 libcrypto"; \
		hint="macOS: xcode-select --install, then brew install glib glib-networking openssl@3 pkg-config cmake ninja"; \
		[ -d "`brew --prefix glib-networking 2>/dev/null`/lib/gio/modules" ] || missing=" glib-networking"; \
	elif [ -n "$(HEADLESS_ON)" ]; then \
		pkgs="glib-2.0 gio-2.0 gio-unix-2.0 libcrypto"; \
		hint="Fedora: sudo dnf install glib2-devel openssl-devel glib-networking cmake ninja-build gcc-c++ (HEADLESS=ON: no display)"; \
	elif echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		pkgs="gtk4 epoxy pangocairo gdk-pixbuf-2.0 libcrypto"; \
		hint="MSYS2 UCRT64: pacman -S mingw-w64-ucrt-x86_64-gtk4 mingw-w64-ucrt-x86_64-libepoxy mingw-w64-ucrt-x86_64-pango mingw-w64-ucrt-x86_64-gdk-pixbuf2 mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gtest make"; \
	else \
		pkgs="gtk4 epoxy pangocairo gio-unix-2.0 gdk-pixbuf-2.0 libcrypto libpipewire-0.3"; \
		hint="Fedora: sudo dnf install gtk4-devel libepoxy-devel pango-devel gdk-pixbuf2-devel openssl-devel pipewire-devel gtest-devel cmake ninja-build gcc-c++ tmux"; \
	fi; \
	for pkg in $$pkgs; do \
		pkg-config --exists $$pkg || missing="$$missing $$pkg"; \
	done; \
	for tool in cmake ninja c++; do \
		command -v $$tool >/dev/null || missing="$$missing $$tool"; \
	done; \
	if [ -n "$$missing" ]; then echo "Missing:$$missing"; echo "$$hint"; exit 1; \
	else echo "All build dependencies found."; fi

$(BUILD_DIR)/build.ninja:
	cmake -S . -B $(BUILD_DIR) -G Ninja -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(CMAKE_HEADLESS)

configure: $(BUILD_DIR)/build.ninja

build: configure
	@if [ -n "$(HEADLESS_ON)" ]; then echo "HEADLESS=ON: building only the programs that need no display."; fi
	cmake -S . -B $(BUILD_DIR) -DGIBSON_TESTS=$(TESTS) $(CMAKE_HEADLESS) >/dev/null
	cmake --build $(BUILD_DIR)

test: TESTS = ON
test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure -LE slow

# The slow tests: virtual machines (qemu with KVM and Fedora cloud images, downloaded once into
# ~/.cache/gibson-vm) with real sshd between them. Minutes, so apart from `make test`. A test
# that cannot run here (no qemu, KVM or network) says skipped. See tests/vm/lib.sh.
test-slow: TESTS = ON
test-slow: build
	cmake -S . -B $(BUILD_DIR) -DGIBSON_TESTS=ON -DGIBSON_SLOW_TESTS=ON $(CMAKE_HEADLESS) >/dev/null
	cmake --build $(BUILD_DIR)
	ctest --test-dir $(BUILD_DIR) --output-on-failure -L slow

# The tests again, built with AddressSanitizer and UBSan in their own folder:
# reading freed memory, an overflow or undefined behaviour fails the test that
# did it, with the line. Leaks are not reported (GLib and Mesa keep memory for
# the life of the process). Sanitized compiles are heavy: it runs at low
# priority on half the cores (ASAN_JOBS= changes that).
ASAN_DIR ?= build-asan
ASAN_CORES ?= $(shell nproc 2>/dev/null || echo 4)
ASAN_JOBS ?= $(shell echo $$(( ($(ASAN_CORES) + 1) / 2 )))
test-asan:
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		echo "AddressSanitizer stays on Linux."; exit 0; \
	fi
	cmake -S . -B $(ASAN_DIR) -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGIBSON_SANITIZE=ON
	nice -n 19 cmake --build $(ASAN_DIR) -j $(ASAN_JOBS)
	ASAN_OPTIONS=detect_leaks=0:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
		nice -n 19 ctest --test-dir $(ASAN_DIR) --output-on-failure -j $(ASAN_JOBS)

dev: build
	$(BUILD_DIR)/gibson-desktop --windowed $(ARGS)

# Windows will not replace a program that is running, but lets it be renamed:
# each one that changed moves aside (removed by a later install, once it has
# stopped). gibson-supervisor.ini tells gibson-supervisor, which starts at login
# without MSYS2's PATH, where Gibson's DLLs and MSYS2's bash are.
install-files: $(if $(PREBUILT),,build)
	install -d $(BIN_DIR) $(PREFIX)/share/gibson/icons $(PREFIX)/share/gibson/icons/devices $(PREFIX)/share/gibson/icons/services $(PREFIX)/share/gibson/icons/services/figure $(PREFIX)/share/gibson/icons/workers/figure $(PREFIX)/share/gibson/services $(PREFIX)/share/gibson/audit $(PREFIX)/share/gibson/devices $(PREFIX)/share/gibson/update
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		for f in gibson-desktop gibson-attach gibson-gen gibson-supervisor; do \
			rm -f $(BIN_DIR)/$$f.exe.old-* 2>/dev/null || true; \
			if [ -f $(BIN_DIR)/$$f.exe ] && ! cmp -s $(BUILD_DIR)/$$f.exe $(BIN_DIR)/$$f.exe; then \
				mv -f $(BIN_DIR)/$$f.exe $(BIN_DIR)/$$f.exe.old-`date +%s%N`; \
			fi; \
			echo "install -m 755 $(BUILD_DIR)/$$f.exe $(BIN_DIR)/$$f.exe"; \
			install -m 755 $(BUILD_DIR)/$$f.exe $(BIN_DIR)/$$f.exe || exit 1; \
		done; \
		printf 'path=%s\npath=%s\nmsystem=%s\n' "`cygpath -w $${MINGW_PREFIX:-/ucrt64}/bin`" "`cygpath -w /usr/bin`" "$${MSYSTEM:-UCRT64}" \
			> $(BIN_DIR)/gibson-supervisor.ini; \
	else \
		if [ -z "$(HEADLESS_ON)" ]; then install -m 755 $(BUILD_DIR)/gibson-desktop $(BIN_DIR)/gibson-desktop || exit 1; fi; \
		install -m 755 $(BUILD_DIR)/gibson $(BIN_DIR)/gibson && \
		install -m 755 $(BUILD_DIR)/gibson-attach $(BIN_DIR)/gibson-attach && \
		install -m 755 $(BUILD_DIR)/gibson-gen $(BIN_DIR)/gibson-gen && \
		install -m 755 $(BUILD_DIR)/gibson-audit $(BIN_DIR)/gibson-audit || exit 1; \
	fi
	install -m 755 scripts/gen-dispatch $(BIN_DIR)/gen-dispatch
	install -m 755 scripts/gibson-run $(BIN_DIR)/gibson-run
	install -m 755 scripts/gibson-update $(BIN_DIR)/gibson-update
	install -m 755 scripts/setup-generate $(PREFIX)/share/gibson/setup-generate
	install -m 755 scripts/vps-install.sh $(PREFIX)/share/gibson/vps-install.sh
	install -m 755 scripts/ssh-askpass $(PREFIX)/share/gibson/ssh-askpass
	@# Jobs from paired computers (gen-dispatch's run worker); GENERATE=off leaves gibson.conf alone.
	@# It leaves gen-jobs and [gen-resources] (several jobs at once) to the owner: one job at a time until set.
	@if [ "$(GENERATE)" != off ]; then python3 $(PREFIX)/share/gibson/setup-generate $(BIN_DIR)/gen-dispatch; fi
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		echo "Windows: gibson-supervisor starts Gibson as the desktop; the GNOME extension is not installed."; \
	elif [ -n "$(HEADLESS_ON)" ]; then \
		echo "HEADLESS=ON: no desktop here, so the GNOME extension is not installed."; \
	else \
		install -d $(EXT_DIR) && install -m 644 extension/metadata.json extension/extension.js extension/jobs.js extension/settings.js extension/prefs.js $(EXT_DIR)/ || exit 1; \
	fi
	@os=`uname -s`; \
	if [ "$$os" = Linux ]; then $(MAKE) --no-print-directory install-unit; fi
	install -m 644 data/icons/*.svg $(PREFIX)/share/gibson/icons/
	install -m 644 data/icons/devices/*.glb $(PREFIX)/share/gibson/icons/devices/
	install -m 644 data/icons/services/*.glb $(PREFIX)/share/gibson/icons/services/
	install -m 644 data/icons/services/figure/*.ini data/icons/services/figure/*.glb $(PREFIX)/share/gibson/icons/services/figure/
	install -m 644 data/icons/workers/figure/*.ini data/icons/workers/figure/*.glb $(PREFIX)/share/gibson/icons/workers/figure/
	install -m 644 data/services/*.ini $(PREFIX)/share/gibson/services/
	install -m 644 data/audit/*.json data/audit/README.md $(PREFIX)/share/gibson/audit/
	install -m 644 data/devices/*.json data/devices/*.ini data/devices/README.md $(PREFIX)/share/gibson/devices/
	install -m 755 scripts/apply-update.sh $(PREFIX)/share/gibson/update/apply-update.sh
	@# Where the source is, for Update Gibson There; as C:/... on Windows, where Gibson is not an MSYS program.
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		cygpath -m '$(CURDIR)' > $(PREFIX)/share/gibson/source; \
	else \
		printf '%s\n' '$(CURDIR)' > $(PREFIX)/share/gibson/source; \
	fi

# gibson.service, written and enabled (Linux, where the user has a systemd manager). Not started here:
# install and install-headless start it, reload restarts it. Written in the data folder
# when ~/.config/systemd/user is not this user's (enabling it may then fail: the hint says why).
install-unit:
	@if ! command -v systemctl >/dev/null || ! systemctl --user show-environment >/dev/null 2>&1; then \
		echo "No systemd user manager here: the desktop shares by itself."; exit 0; \
	fi; \
	dir=$(UNIT_DIR); \
	if ! mkdir -p $$dir 2>/dev/null || [ ! -w $$dir ]; then dir=$(UNIT_DIR_DATA); mkdir -p $$dir; fi; \
	sed 's|@BIN_DIR@|$(BIN_DIR)|g' data/systemd/$(UNIT_NAME).in > $$dir/$(UNIT_NAME) && chmod 644 $$dir/$(UNIT_NAME) && \
	systemctl --user daemon-reload && \
	{ systemctl --user enable $(UNIT_NAME) >/dev/null 2>&1 || \
		echo "Could not enable $(UNIT_NAME) to start at login: ~/.config/systemd is not yours (sudo chown -R $$USER: ~/.config/systemd)."; }

# A computer with no screen: gibson as a systemd user service, started
# now and at every boot (with lingering, also before anyone logs in). On macOS a
# launchd agent, started now and at every login.
install-headless: install-files
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then echo "gibson is for Linux and macOS."; exit 1; fi
ifeq ($(UNAME_S),Darwin)
	install -d $(dir $(AGENT_FILE)) $(dir $(AGENT_LOG))
	sed -e 's|@BIN_DIR@|$(BIN_DIR)|g' -e 's|@LOG@|$(AGENT_LOG)|g' data/launchd/$(AGENT_LABEL).plist.in > $(AGENT_FILE)
	chmod 644 $(AGENT_FILE)
	-@launchctl bootout $(AGENT_DOMAIN)/$(AGENT_LABEL) 2>/dev/null
	launchctl bootstrap $(AGENT_DOMAIN) $(AGENT_FILE)
	@echo
	@echo "Installed. gibson runs now as a launchd agent ($(AGENT_LABEL)):"
	@echo "  tail -f $(AGENT_LOG)     its log"
	@echo "  gibson status | pair <computer>"
	@echo "Other computers reach it by logging in with ssh: turn on Remote Login (System Settings,"
	@echo "General, Sharing) and put their keys in ~/.ssh/authorized_keys."
	@echo "It starts at every login; for a Mac nobody logs in to, turn on automatic login."
	@echo "If other computers do not see this one, allow gibson in System Settings,"
	@echo "Privacy & Security, Local Network."
else
	systemctl --user restart $(UNIT_NAME)
	@echo
	@echo "Installed. gibson runs now as a user service:"
	@echo "  journalctl --user -u gibson -f     its log"
	@echo "  gibson status | pair <computer>"
	@echo "Other computers reach it by logging in with ssh as this user (sshd running, their keys in"
	@echo "~/.ssh/authorized_keys); Gibson has no port of its own."
	@if [ "`loginctl show-user $$USER -p Linger --value 2>/dev/null`" != yes ]; then \
		echo "To keep it running with nobody logged in (and start it at boot):"; \
		echo "  sudo loginctl enable-linger $$USER"; \
	fi
	@if pgrep -xf '$(BIN_DIR)/gibson-desktop' >/dev/null 2>&1; then \
		echo "The desktop is running here too: it attaches to the service."; \
	fi
endif

# `--headless` on its own is the same install. Beside another goal it is only a
# marker: `make build -- --headless` builds as usual and does not start the service.
ifeq ($(MAKECMDGOALS),--headless)
--headless: install-headless
	@:
else
--headless:
	@:
endif

ifneq ($(HEADLESS_INSTALL),)
install: install-headless
	@:
else
install: install-files
	@os=`uname -s`; \
	if [ "$$os" = Darwin ]; then \
		echo; \
		echo "Installed the headless programs. macOS has no Gibson desktop: make install-headless"; \
		echo "starts gibson as a launchd agent."; \
	elif echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		"$(BIN_DIR)/gibson-supervisor.exe" --install || exit 1; \
		echo; \
		echo "Installed. Gibson is the desktop now (primary monitor), and starts at every login."; \
		echo "Its output goes to %LOCALAPPDATA%\\gibson\\gibson.log; make uninstall stops it."; \
		echo "Allow UDP 47615 and inbound TCP in Windows Firewall so other Gibsons can see this one."; \
	else \
		if systemctl --user is-enabled --quiet $(UNIT_NAME) 2>/dev/null; then \
			systemctl --user restart $(UNIT_NAME) && echo "gibson, the service, runs now (journalctl --user -u gibson -f)."; \
		fi; \
		echo; \
		echo "Installed. Log out and back in once, then run:"; \
		echo "  gnome-extensions enable $(EXT_UUID)"; \
		echo "The extension starts Gibson as the desktop (and restarts it if it exits)."; \
	fi
endif

# The extension restarts Gibson about a second after it exits, from the new
# binary. Only the desktop instance is stopped (windowed ones have arguments).
# Changes to extension.js still need a new GNOME Shell session. On Windows
# gibson-supervisor restarts it at once; a new gibson-supervisor itself takes over
# at the next login.
reload: install-files
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		if "$(BIN_DIR)/gibson-supervisor.exe" --restart; then \
			echo "Restarted: Gibson is coming up on the new build."; \
		else \
			echo "Gibson is not running as the desktop; nothing to restart."; \
		fi; \
		if ls $(BIN_DIR)/gibson-supervisor.exe.old-* >/dev/null 2>&1; then \
			echo "gibson-supervisor changed too: the new one takes over at the next login."; \
		fi; \
	else \
		restarted=0; \
		if command -v systemctl >/dev/null && { systemctl --user is-active --quiet $(UNIT_NAME) || systemctl --user is-enabled --quiet $(UNIT_NAME); } 2>/dev/null; then \
			systemctl --user restart $(UNIT_NAME) && echo "Restarted gibson, the service, on the new build." && restarted=1; \
		fi; \
		if pkill -xf '$(BIN_DIR)/gibson-desktop'; then \
			echo "Restarted: the extension brings the new desktop up in a second."; restarted=1; \
		fi; \
		if [ "$$os" = Darwin ] && launchctl print $(AGENT_DOMAIN)/$(AGENT_LABEL) >/dev/null 2>&1; then \
			launchctl kickstart -k $(AGENT_DOMAIN)/$(AGENT_LABEL) && echo "Restarted gibson on the new build." && restarted=1; \
		fi; \
		if [ $$restarted = 0 ]; then echo "Neither gibson nor gibson-desktop is running; nothing to restart."; fi; \
	fi

# Updates another computer over SSH, no Git: sends this tree, builds it there,
# keeps the old binary as gibson-desktop.prev and reloads. DRY=1 only lists the changes.
#   make remote-update REMOTE=user@host [REMOTE_DIR=~/git/gibson] [DRY=1]
remote-update:
	@REMOTE='$(REMOTE)' REMOTE_DIR='$(REMOTE_DIR)' DRY='$(DRY)' scripts/remote-update.sh

# Updates this computer and every other one in one go: the ones in ~/.config/gibson/fleet, in
# `hosts=` and the paired ones Gibson knows. Each is looked at first (a desktop, a headless PC
# and a rented server need no different handling), builds happen in parallel, and it asks before
# restarting anything. See scripts/update-all.sh for the options.
#   make update-all [ARGS="--build-only"]   (ARGS="--check" only looks, "--dry-run" lists what would be sent)
update-all:
	@scripts/update-all.sh $(ARGS)

# Sets up a rented computer (a VPS) over SSH as a Gibson worker: packages, a
# user, the firewall, this source, a headless build and its service. Gibson's
# Add Computer… does the same, and pairs it. Run again to update.
#   make vps-install REMOTE=root@203.0.113.7 [VPS_USER=gibson]
vps-install:
	@scripts/vps-install.sh $(if $(VPS_USER),--user '$(VPS_USER)') '$(REMOTE)'

# Builds the headless programs for macOS here on Linux (osxcross) and packs them
# with their libraries in dist/gibson-macos-<arch>.tar.gz; on the Mac,
# unpack it and run its install.sh. See scripts/macos-cross.sh.
#   make macos-cross [ARCH=arm64|x86_64] [OSXCROSS=~/osxcross/target]
macos-cross:
	@ARCH='$(or $(ARCH),arm64)' scripts/macos-cross.sh

# Builds Gibson for a 64-bit Raspberry Pi and packs dist/gibson-rpi-arm64.tar.gz,
# linked against Debian 13 (current Raspberry Pi OS). Gibson's window needs
# GTK 4.10 or newer. On the Pi, unpack it and run install.sh. See scripts/rpi-cross.sh.
#   make rpi-cross [SUITE=trixie]
rpi-cross:
	@scripts/rpi-cross.sh

# A Fedora live ISO: GRUB offers the Gibson desktop or a text console with
# gibson. Needs root, lorax, and xorriso. See scripts/live-image.sh.
live:
	@scripts/live-image.sh

uninstall:
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		if [ -x "$(BIN_DIR)/gibson-supervisor.exe" ]; then "$(BIN_DIR)/gibson-supervisor.exe" --uninstall || true; fi; \
		rm -f $(BIN_DIR)/gibson-supervisor.exe $(BIN_DIR)/gibson-supervisor.ini $(BIN_DIR)/*.exe.old-* 2>/dev/null || true; \
	elif [ "$$os" = Darwin ]; then \
		launchctl bootout $(AGENT_DOMAIN)/$(AGENT_LABEL) 2>/dev/null || true; \
		rm -f $(AGENT_FILE); \
	else \
		command -v gnome-extensions >/dev/null && gnome-extensions disable $(EXT_UUID) || true; \
		if [ -f $(UNIT_DIR)/$(UNIT_NAME) ] || [ -f $(UNIT_DIR_DATA)/$(UNIT_NAME) ]; then \
			systemctl --user disable --now $(UNIT_NAME) || true; \
			rm -f $(UNIT_DIR)/$(UNIT_NAME) $(UNIT_DIR_DATA)/$(UNIT_NAME); \
			systemctl --user daemon-reload || true; \
		fi; \
	fi
	rm -f $(BIN_DIR)/gibson-desktop $(BIN_DIR)/gibson $(BIN_DIR)/gibson-attach $(BIN_DIR)/gibson-gen $(BIN_DIR)/gen-dispatch $(BIN_DIR)/gibson-run $(BIN_DIR)/gibson-update
	rm -f $(PREFIX)/share/gibson/setup-generate $(PREFIX)/share/gibson/vps-install.sh $(PREFIX)/share/gibson/ssh-askpass
	rm -rf $(EXT_DIR)

clean:
	rm -rf $(BUILD_DIR) $(ASAN_DIR)
