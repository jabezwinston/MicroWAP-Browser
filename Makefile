#
# MicroWAP Browser — top-level Makefile: the MicroWAP PC browser
#
#   make sim        the PC browser, a phone in an X11 window (extras/MicroWAP_PC),
#                   at the device's 128x64 (make sim128: the same)
#   make sim240     the same at 240x160, in build/sim240
#   make sim-win    one static Windows exe (i686 mingw, XP and later)
#   make sim-mac    a Mac app, macOS 11+ on Intel and Apple silicon
#                   (osxcross), in build/mac/MicroWAP.app
#   make clean      remove build/
#
# The library itself is built by arduino-cli / PlatformIO from src/.
#

CC      = gcc
BUILD   = build
SRC     = src
SIM_DIR = extras/MicroWAP_PC

# ---- The library, by layer --------------------------------------------------
TEXT_SRCS = \
    $(SRC)/text/utf8.c \
    $(SRC)/text/charset.c \
    $(SRC)/text/dom.c \
    $(SRC)/text/wml.c \
    $(SRC)/text/wbxml.c \
    $(SRC)/text/url.c

SCRIPT_SRCS = \
    $(SRC)/script/compile.c \
    $(SRC)/script/load.c \
    $(SRC)/script/vm.c \
    $(SRC)/script/lib.c

NET_SRCS = \
    $(SRC)/net/fetch.c \
    $(SRC)/net/wsp.c \
    $(SRC)/net/http.c \
    $(SRC)/net/wtls.c \
    $(SRC)/net/crypto.c

UI_SRCS = \
    $(SRC)/ui/font.c \
    $(SRC)/ui/gfx.c \
    $(SRC)/ui/browser.c \
    $(SRC)/ui/layout.c

BROWSER_SRCS = \
    $(SRC)/browser/host.c \
    $(SRC)/browser/keys.c \
    $(SRC)/browser/nav.c \
    $(SRC)/browser/vars.c \
    $(SRC)/browser/form.c \
    $(SRC)/browser/screens.c \
    $(SRC)/browser/home.c \
    $(SRC)/browser/places.c \
    $(SRC)/browser/script.c

IME_SRCS = \
    $(SRC)/ime/multitap.c \
    $(SRC)/ime/t9.c

CORE_SRCS = \
    $(TEXT_SRCS) \
    $(SCRIPT_SRCS) \
    $(NET_SRCS) \
    $(UI_SRCS) \
    $(BROWSER_SRCS) \
    $(IME_SRCS)

EXTRA_CFLAGS ?=
CFLAGS_BASE = -Wall -Wextra -g3 -O2 -std=c11 -MMD -MP \
              -Wno-format-truncation -Wno-stringop-truncation \
              -I$(SRC) $(EXTRA_CFLAGS)

# https:// in the PC adapter (net_posix.c) through mbedTLS, built static
# for this machine by extras/MicroWAP_PC/fetch.sh into third_party/ (once)
TP_DIR       = third_party
TP_NATIVE    = $(TP_DIR)/install-native
MBEDTLS_LIBS = -lmbedtls -lmbedx509 -lmbedcrypto
TLS_CFLAGS   = -DNET_POSIX_TLS=1 -I$(TP_NATIVE)/include
TLS_LIBS     = -L$(TP_NATIVE)/lib $(MBEDTLS_LIBS)
TLS_DEP      = $(TP_NATIVE)/lib/libmbedtls.a

# ---- PC browser -------------------------------------------------------------
# The screen: the device's (SSD1306, 128x64) at 3x.  SIM_SIZE= (empty)
# leaves the desktop profile's 240x160 at 2x (wap_config.h), as make
# sim240 does.
SIM_SIZE ?= -DSCREEN_WIDTH=128 -DSCREEN_HEIGHT=64 -DSCREEN_SCALE=3
# Extra flags for make sim / sim240 (SIM_DEV_FLAGS) and for the release
# builds, sim-win and sim-mac (REL_DEV_FLAGS); empty unless a local
# dev.mk sets them
SIM_DEV_FLAGS ?=
REL_DEV_FLAGS ?=
# make sim links the system's libX11; the release exes link everything.
SIM_COMMON = \
    $(SIM_DIR)/pc_simulator.c \
    $(SIM_DIR)/phone.c \
    $(SIM_DIR)/sim_loop.c \
    $(SIM_DIR)/sim_socket.c \
    $(SIM_DIR)/host_none.c \
    $(SIM_DIR)/net_posix.c \
    $(SIM_DIR)/store_posix.c \
    $(CORE_SRCS)

SIM_BIN  = $(BUILD)/sim
SIM240_BIN  = $(BUILD)/sim240/sim
SIM_LDFLAGS = -lX11 $(TLS_LIBS) -lm

# ---- The Windows exe: fully static, one file ---------------------------------
# i686 mingw, GDI + Winsock, runs on XP and later; extras/MicroWAP_PC/fetch.sh
# win32 builds its mbedTLS first.
WIN_CC    = i686-w64-mingw32-gcc
WIN_EXE   = $(BUILD)/win32/microwap.exe
WIN_CFLAGS = -O2 -std=c11 -Wall -Wextra -Wno-format-truncation -Wno-stringop-truncation \
             -ffunction-sections -fdata-sections -I$(SRC) -I$(SIM_DIR) \
             $(SIM_SIZE) -DPLATFORM_PC=1 $(REL_DEV_FLAGS) -DNET_POSIX_TLS=1 \
             $(EXTRA_CFLAGS)
TP_WIN    = $(TP_DIR)/install-win32

# ---- The Mac app: macOS 11+, Intel and Apple silicon -------------------------
# Cross-built with osxcross (SDK 15.4; OSXCROSS= names its bin/): one
# binary per arch (Cocoa + BSD sockets, mbedTLS from extras/MicroWAP_PC/fetch.sh
# mac-<arch>), lipo'd into MicroWAP.app and signed ad hoc by rcodesign
# (RCODESIGN=, else the one on PATH), as an arm64 Mac refuses unsigned
# code.  It opens with a right-click > Open the first time (it is not
# notarised).
MAC_DIR    = $(BUILD)/mac
MAC_APP    = $(MAC_DIR)/MicroWAP.app
MAC_ARCHS  = x86_64 arm64
MAC_SLICES = $(foreach arch,$(MAC_ARCHS),$(MAC_DIR)/$(arch)/microwap)
# _DARWIN_C_SOURCE: the BSD names (INADDR_LOOPBACK) beside _POSIX_C_SOURCE
MAC_CFLAGS = -O2 -std=c11 -Wall -Wextra -Wno-string-concatenation -mmacosx-version-min=11.0 \
             -D_DARWIN_C_SOURCE -I$(SRC) -I$(SIM_DIR) \
             $(SIM_SIZE) -DPLATFORM_PC=1 $(REL_DEV_FLAGS) -DNET_POSIX_TLS=1 \
             $(EXTRA_CFLAGS)

# Local additions, when there: may add to SIM_COMMON and set the flags
# above, before the rules below read them
-include dev.mk

RCODESIGN ?= $(shell command -v rcodesign)
SIM_SRCS = \
    $(SIM_COMMON) \
    $(SIM_DIR)/host_x11.c
SIM_OBJS = $(patsubst %.c,$(BUILD)/obj/%.o,$(SIM_SRCS))
SIM_CFLAGS  = $(CFLAGS_BASE) $(SIM_SIZE) -DPLATFORM_PC=1 $(SIM_DEV_FLAGS) \
              -I$(SIM_DIR) $(TLS_CFLAGS)
WIN_DEPS  = $(SIM_COMMON) $(wildcard $(SRC)/*.h $(SRC)/*/*.h $(SIM_DIR)/*.h)

# ---- Targets ----------------------------------------------------------------
.PHONY: FORCE all sim sim128 sim240 sim-win sim-mac clean
.DEFAULT_GOAL := all

all: sim

sim: $(SIM_BIN)
sim128: sim

# 240x160 at 2x, in a tree of its own
sim240:
	@$(MAKE) --no-print-directory sim BUILD=$(BUILD)/sim240 SIM_SIZE=

$(SIM_BIN): $(SIM_OBJS)
	@echo [LD] $@
	@$(CC) -o $@ $^ $(SIM_LDFLAGS)

# The objects remember the flags they were built with: a changed
# SIM_SIZE, SIM_DEV_FLAGS or EXTRA_CFLAGS rebuilds them
SIM_FLAGS_STAMP = $(BUILD)/obj/.flags
$(SIM_FLAGS_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo '$(SIM_SIZE) $(SIM_DEV_FLAGS) $(EXTRA_CFLAGS)' | cmp -s - $@ || echo '$(SIM_SIZE) $(SIM_DEV_FLAGS) $(EXTRA_CFLAGS)' > $@

$(BUILD)/obj/%.o: %.c $(SIM_FLAGS_STAMP) | $(TLS_DEP)
	@mkdir -p $(dir $@)
	@echo [CC] $<
	@$(CC) $(SIM_CFLAGS) -c -o $@ $<

$(TLS_DEP):
	extras/MicroWAP_PC/fetch.sh native

sim-win: $(WIN_EXE)

WIN_FLAGS_STAMP = $(BUILD)/win32/.flags
$(WIN_FLAGS_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo '$(SIM_SIZE) $(REL_DEV_FLAGS) $(EXTRA_CFLAGS)' | cmp -s - $@ || echo '$(SIM_SIZE) $(REL_DEV_FLAGS) $(EXTRA_CFLAGS)' > $@

$(WIN_EXE): $(WIN_DEPS) $(SIM_DIR)/host_win32.c $(SIM_DIR)/sim.rc $(WIN_FLAGS_STAMP)
	@mkdir -p $(dir $@)
	@test -f $(TP_WIN)/lib/libmbedtls.a || extras/MicroWAP_PC/fetch.sh win32
	@i686-w64-mingw32-windres $(SIM_DIR)/sim.rc -O coff -o $(BUILD)/win32/sim_rc.o
	@echo [LD] $@
	@$(WIN_CC) $(WIN_CFLAGS) -m32 -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 \
	    -D__USE_MINGW_ANSI_STDIO=1 -I$(TP_WIN)/include -o $@ \
	    $(SIM_COMMON) $(SIM_DIR)/host_win32.c $(BUILD)/win32/sim_rc.o \
	    -static -static-libgcc -mwindows -Wl,--gc-sections -L$(TP_WIN)/lib $(MBEDTLS_LIBS) \
	    -lws2_32 -lgdi32 -luser32 -ladvapi32 -lcrypt32
	@i686-w64-mingw32-strip $@

sim-mac: $(MAC_APP)/Contents/MacOS/microwap

MAC_FLAGS_STAMP = $(MAC_DIR)/.flags
$(MAC_FLAGS_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo '$(SIM_SIZE) $(REL_DEV_FLAGS) $(EXTRA_CFLAGS)' | cmp -s - $@ || echo '$(SIM_SIZE) $(REL_DEV_FLAGS) $(EXTRA_CFLAGS)' > $@

$(MAC_DIR)/%/microwap: $(WIN_DEPS) $(SIM_DIR)/host_cocoa.m $(MAC_FLAGS_STAMP)
	@test -n "$(OSXCROSS)" || { echo "OSXCROSS= osxcross's bin/ folder (SDK 15.4) is needed" >&2; exit 1; }
	@mkdir -p $(dir $@)
	@test -f $(TP_DIR)/install-mac-$*/lib/libmbedtls.a || OSXCROSS="$(OSXCROSS)" extras/MicroWAP_PC/fetch.sh mac-$*
	@echo [LD] $@
	@PATH="$(OSXCROSS):$$PATH" $(OSXCROSS)/$*-apple-darwin24.4-clang $(MAC_CFLAGS) \
	    -I$(TP_DIR)/install-mac-$*/include -fobjc-arc -o $@ \
	    $(SIM_COMMON) $(SIM_DIR)/host_cocoa.m -Wl,-dead_strip \
	    -L$(TP_DIR)/install-mac-$*/lib $(MBEDTLS_LIBS) -framework Cocoa -framework Security
	@$(OSXCROSS)/$*-apple-darwin24.4-strip -no_code_signature_warning $@

$(MAC_APP)/Contents/MacOS/microwap: $(MAC_SLICES) $(SIM_DIR)/Info.plist $(SIM_DIR)/sim.icns
	@test -x "$(RCODESIGN)" || { echo "rcodesign not found (RCODESIGN=): arm64 Macs would refuse the app" >&2; exit 1; }
	@rm -rf $(MAC_APP)
	@mkdir -p $(MAC_APP)/Contents/MacOS $(MAC_APP)/Contents/Resources
	@$(OSXCROSS)/x86_64-apple-darwin24.4-lipo -create $(MAC_SLICES) -output $@
	@cp $(SIM_DIR)/Info.plist $(MAC_APP)/Contents/Info.plist
	@printf 'APPL????' > $(MAC_APP)/Contents/PkgInfo
	@cp $(SIM_DIR)/sim.icns $(MAC_APP)/Contents/Resources/microwap.icns
	@"$(RCODESIGN)" sign $(MAC_APP) >/dev/null 2>&1
	@echo [APP] $(MAC_APP)

# ---- Housekeeping -----------------------------------------------------------
clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
