# Build the host-side PipeWire capture helper without Nix.
#
#   make -j$(nproc)
#   make install PREFIX="$HOME/.local"
#
# The output layout matches a Nix result: build/capture/bin/livehime-capture.

CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -Wall -Wextra
CPPFLAGS ?=
LDFLAGS ?=
PREFIX ?= $(HOME)/.local
BINDIR ?= $(PREFIX)/bin
DESTDIR ?=

CAPTURE_DEPS := gio-2.0 libpipewire-0.3
CAPTURE_CFLAGS := $(shell $(PKG_CONFIG) --cflags $(CAPTURE_DEPS) 2>/dev/null)
CAPTURE_LIBS := $(shell $(PKG_CONFIG) --libs $(CAPTURE_DEPS) 2>/dev/null)
CAPTURE_BIN := build/capture/bin/livehime-capture
LAUNCHER := src/runtime/livehime-launch
LAUNCHER_BIN := build/capture/bin/livehime-launch

.PHONY: all capture check-deps install clean

all: capture

capture: $(CAPTURE_BIN) $(LAUNCHER_BIN)

$(CAPTURE_BIN): src/capture/livehime-capture.c | check-deps
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CAPTURE_CFLAGS) -o $@ $< $(LDFLAGS) $(CAPTURE_LIBS) -lm

$(LAUNCHER_BIN): $(LAUNCHER)
	@mkdir -p $(dir $@)
	install -m 755 $< $@

check-deps:
	@command -v "$(PKG_CONFIG)" >/dev/null 2>&1 || { \
		echo "error: $(PKG_CONFIG) not found; install pkg-config/pkgconf" >&2; exit 1; }
	@$(PKG_CONFIG) --exists $(CAPTURE_DEPS) || { \
		echo "error: missing development files for $(CAPTURE_DEPS)" >&2; \
		echo "install libpipewire-0.3-dev and libglib2.0-dev (Debian), pipewire and glib2 (Arch), or pipewire-devel and glib2-devel (Fedora)" >&2; \
		exit 1; }

install: $(CAPTURE_BIN) $(LAUNCHER_BIN)
	install -d "$(DESTDIR)$(BINDIR)"
	install -m 755 "$(CAPTURE_BIN)" "$(DESTDIR)$(BINDIR)/livehime-capture"
	install -m 755 "$(LAUNCHER_BIN)" "$(DESTDIR)$(BINDIR)/livehime-launch"

clean:
	rm -rf build/capture
