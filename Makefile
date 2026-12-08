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
OVERLAY_DEPS := x11
OVERLAY_CFLAGS := $(shell $(PKG_CONFIG) --cflags $(OVERLAY_DEPS) 2>/dev/null)
OVERLAY_LIBS := $(shell $(PKG_CONFIG) --libs $(OVERLAY_DEPS) 2>/dev/null)
OVERLAY_BIN := build/capture/bin/livehime-overlay-hide
LAUNCHER := src/runtime/livehime-launch
LAUNCHER_BIN := build/capture/bin/livehime-launch
CONTROL := src/runtime/livehime-helper
CONTROL_BIN := build/capture/bin/livehime-helper

MINGW_CC ?= x86_64-w64-mingw32-gcc
TEST_SRCS := dxgi-factory-test dxgi-obs-test monitor-test swapchain-test
TEST_BINS := $(addprefix build/tests/, $(addsuffix .exe, $(TEST_SRCS)))
TEST_LIBS := -ld3d11 -ldxgi -ldxguid -lole32 -luuid

.PHONY: all capture tests check-deps check-mingw install clean

all: capture

capture: $(CAPTURE_BIN) $(OVERLAY_BIN) $(LAUNCHER_BIN) $(CONTROL_BIN)

$(CAPTURE_BIN): src/capture/livehime-capture.c | check-deps
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CAPTURE_CFLAGS) -o $@ $< $(LDFLAGS) $(CAPTURE_LIBS) -lm

$(OVERLAY_BIN): src/runtime/livehime-overlay-hide.c | check-deps
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OVERLAY_CFLAGS) -o $@ $< $(LDFLAGS) $(OVERLAY_LIBS)

$(LAUNCHER_BIN): $(LAUNCHER)
	@mkdir -p $(dir $@)
	install -m 755 $< $@

$(CONTROL_BIN): $(CONTROL)
	@mkdir -p $(dir $@)
	install -m 755 $< $@

tests: check-mingw $(TEST_BINS)

$(TEST_BINS): build/tests/%.exe: tests/%.c | check-mingw
	@mkdir -p $(dir $@)
	$(MINGW_CC) -O2 -Wall -o $@ $< $(TEST_LIBS)

check-deps:
	@command -v "$(PKG_CONFIG)" >/dev/null 2>&1 || { \
		echo "error: $(PKG_CONFIG) not found; install pkg-config/pkgconf" >&2; exit 1; }
	@$(PKG_CONFIG) --exists $(CAPTURE_DEPS) || { \
		echo "error: missing development files for $(CAPTURE_DEPS)" >&2; \
		echo "install libpipewire-0.3-dev and libglib2.0-dev (Debian), pipewire and glib2 (Arch), or pipewire-devel and glib2-devel (Fedora)" >&2; \
		exit 1; }
	@$(PKG_CONFIG) --exists $(OVERLAY_DEPS) || { \
		echo "error: missing development files for $(OVERLAY_DEPS)" >&2; \
		echo "install libx11-dev (Debian), libx11 (Arch), or libX11-devel (Fedora)" >&2; \
		exit 1; }

check-mingw:
	@command -v "$(MINGW_CC)" >/dev/null 2>&1 || { \
		echo "error: $(MINGW_CC) not found; install mingw-w64" >&2; exit 1; }

install: $(CAPTURE_BIN) $(OVERLAY_BIN) $(LAUNCHER_BIN) $(CONTROL_BIN)
	install -d "$(DESTDIR)$(BINDIR)"
	install -m 755 "$(CAPTURE_BIN)" "$(DESTDIR)$(BINDIR)/livehime-capture"
	install -m 755 "$(OVERLAY_BIN)" "$(DESTDIR)$(BINDIR)/livehime-overlay-hide"
	install -m 755 "$(LAUNCHER_BIN)" "$(DESTDIR)$(BINDIR)/livehime-launch"
	install -m 755 "$(CONTROL_BIN)" "$(DESTDIR)$(BINDIR)/livehime-helper"

clean:
	rm -rf build/capture build/tests
