# Gibson build & install. `make dev` runs it in a window; `make install` puts
# the binary and the GNOME extension (which launches it as the desktop) in place;
# `make reload` installs and restarts the desktop on the new build, no logout.

BUILD_DIR  ?= build
BUILD_TYPE ?= Release
PREFIX     ?= $(HOME)/.local
BIN_DIR     = $(PREFIX)/bin
EXT_UUID    = gibson@yuripourre.github.com
EXT_DIR     = $(HOME)/.local/share/gnome-shell/extensions/$(EXT_UUID)

.PHONY: all deps-check configure build test test-asan dev install install-files reload remote-update uninstall clean

all: build

# MSYS2 (MINGW/MSYS) is the Windows build. gio-unix and PipeWire stay on Linux.
deps-check:
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		pkgs="gtk4 epoxy pangocairo gdk-pixbuf-2.0 libcrypto"; \
		hint="MSYS2 UCRT64: pacman -S mingw-w64-ucrt-x86_64-gtk4 mingw-w64-ucrt-x86_64-libepoxy mingw-w64-ucrt-x86_64-pango mingw-w64-ucrt-x86_64-gdk-pixbuf2 mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gtest"; \
	else \
		pkgs="gtk4 epoxy pangocairo gio-unix-2.0 gdk-pixbuf-2.0 libcrypto libpipewire-0.3"; \
		hint="Fedora: sudo dnf install gtk4-devel libepoxy-devel pango-devel gdk-pixbuf2-devel openssl-devel pipewire-devel gtest-devel cmake ninja-build gcc-c++"; \
	fi; \
	missing=""; \
	for pkg in $$pkgs; do \
		pkg-config --exists $$pkg || missing="$$missing $$pkg"; \
	done; \
	for tool in cmake ninja c++; do \
		command -v $$tool >/dev/null || missing="$$missing $$tool"; \
	done; \
	if [ -n "$$missing" ]; then echo "Missing:$$missing"; echo "$$hint"; exit 1; \
	else echo "All build dependencies found."; fi

$(BUILD_DIR)/build.ninja:
	cmake -S . -B $(BUILD_DIR) -G Ninja -DCMAKE_BUILD_TYPE=$(BUILD_TYPE)

configure: $(BUILD_DIR)/build.ninja

build: configure
	cmake --build $(BUILD_DIR)

test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure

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
	$(BUILD_DIR)/gibson --windowed $(ARGS)

install-files: build
	install -d $(BIN_DIR) $(EXT_DIR) $(PREFIX)/share/gibson/icons $(PREFIX)/share/gibson/services $(PREFIX)/share/gibson/update
	install -m 755 $(BUILD_DIR)/gibson $(BIN_DIR)/gibson
	install -m 755 $(BUILD_DIR)/gibson-attach $(BIN_DIR)/gibson-attach
	install -m 755 $(BUILD_DIR)/gibson-gen $(BIN_DIR)/gibson-gen
	install -m 755 scripts/gen-dispatch $(BIN_DIR)/gen-dispatch
	install -m 755 scripts/gibson-run $(BIN_DIR)/gibson-run
	install -m 755 scripts/gibson-update $(BIN_DIR)/gibson-update
	install -m 755 scripts/setup-generate $(PREFIX)/share/gibson/setup-generate
	@# Jobs from paired computers (gen-dispatch's run worker); GENERATE=off leaves gibson.conf alone.
	@# It leaves gen-jobs and [gen-resources] (several jobs at once) to the owner: one job at a time until set.
	@if [ "$(GENERATE)" != off ]; then python3 $(PREFIX)/share/gibson/setup-generate $(BIN_DIR)/gen-dispatch; fi
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		echo "Windows runs gibson --windowed; the GNOME extension is not installed."; \
	else \
		install -m 644 extension/metadata.json extension/extension.js $(EXT_DIR)/; \
	fi
	install -m 644 data/icons/ollama.svg data/icons/ollama.glb $(PREFIX)/share/gibson/icons/
	install -m 644 data/services/*.ini $(PREFIX)/share/gibson/services/
	install -m 755 data/update/apply-update.sh $(PREFIX)/share/gibson/update/apply-update.sh
	printf '%s\n' '$(CURDIR)' > $(PREFIX)/share/gibson/source

install: install-files
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		echo; \
		echo "Installed. Run: gibson --windowed"; \
		echo "Allow UDP 47615 and inbound TCP in Windows Firewall so other Gibsons can see this one."; \
	else \
		echo; \
		echo "Installed. Log out and back in once, then run:"; \
		echo "  gnome-extensions enable $(EXT_UUID)"; \
		echo "The extension starts Gibson as the desktop (and restarts it if it exits)."; \
	fi

# The extension restarts Gibson about a second after it exits, from the new
# binary. Only the desktop instance is stopped (windowed ones have arguments).
# Changes to extension.js still need a new GNOME Shell session.
reload: install-files
	@os=`uname -s`; \
	if echo "$$os" | grep -Eq 'MINGW|MSYS|CYGWIN'; then \
		echo "Installed. Start the new build with: gibson --windowed"; \
	elif pkill -xf '$(BIN_DIR)/gibson'; then \
		echo "Restarted: the extension brings the new build up in a second."; \
	else \
		echo "Gibson is not running as the desktop; nothing to restart."; \
	fi

# Updates another computer over SSH, no Git: sends this tree, builds it there,
# keeps the old binary as gibson.prev and reloads. DRY=1 only lists the changes.
#   make remote-update REMOTE=user@host [REMOTE_DIR=~/git/gibson] [DRY=1]
remote-update:
	@REMOTE='$(REMOTE)' REMOTE_DIR='$(REMOTE_DIR)' DRY='$(DRY)' scripts/remote-update.sh

uninstall:
	-gnome-extensions disable $(EXT_UUID)
	rm -f $(BIN_DIR)/gibson $(BIN_DIR)/gibson-attach $(BIN_DIR)/gibson-gen $(BIN_DIR)/gen-dispatch $(BIN_DIR)/gibson-run $(BIN_DIR)/gibson-update
	rm -f $(PREFIX)/share/gibson/setup-generate
	rm -rf $(EXT_DIR)

clean:
	rm -rf $(BUILD_DIR) $(ASAN_DIR)
