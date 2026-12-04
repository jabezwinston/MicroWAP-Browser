#!/usr/bin/env bash
#
# Copyright (C) 2026 Jabez Winston
#
# SPDX-License-Identifier: Apache-2.0
#
# Date : 10-Nov-2026
#
# MicroWAP Browser - the PC simulator's static libraries
#
# Downloads and builds what the simulator links, for one target, into
# third_party/install-<target>/ (headers in include/, .a files in lib/):
#
#   extras/MicroWAP_PC/fetch.sh native   mbedTLS for this machine's gcc (make sim)
#   extras/MicroWAP_PC/fetch.sh win32    mbedTLS for the i686 mingw build (make sim-win)
#   extras/MicroWAP_PC/fetch.sh mac-x86_64|mac-arm64
#                                  one slice of make sim-mac (macOS 11+)
#
# The Mac slices need osxcross with the 15.4 SDK: OSXCROSS names its
# bin/ folder, as in the Makefile.
#
# Tarballs are kept in third_party/src/ (TP_CACHE=DIR: copied from DIR
# first when there).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
TARGET=${1:-native}
TP="$ROOT/third_party"
DL="$TP/src"
SRC="$TP/src/$TARGET"
INST="$TP/install-$TARGET"
mkdir -p "$DL" "$SRC" "$INST/include" "$INST/lib"

MBEDTLS_VER=3.6.2

case "$TARGET" in
native)
    CROSS=""
    CFLAGS_T="-O2 -fPIC"
    ;;
win32)
    CROSS=i686-w64-mingw32-
    # Windows XP's API level; mingw's own C99 printf (XP's msvcrt has none)
    CFLAGS_T="-m32 -O2 -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 -D__USE_MINGW_ANSI_STDIO=1"
    ;;
mac-x86_64 | mac-arm64)
    BIN=${OSXCROSS:?set OSXCROSS to the osxcross bin/ folder}
    CROSS="$BIN/${TARGET#mac-}-apple-darwin24.4-"
    CFLAGS_T="-O2 -mmacosx-version-min=11.0"
    ;;
*)
    echo "usage: $0 native|win32|mac-x86_64|mac-arm64" >&2
    exit 2
    ;;
esac
CC=${CROSS}gcc
AR=${CROSS}ar
case "$TARGET" in
mac-*)
    CC=${CROSS}clang
    export PATH="$BIN:$PATH"    # osxcross's own tools (ld, ranlib) by their plain names too
    ;;
esac

dl() { # <url> <file>
    if [ -f "$DL/$2" ]; then
        return
    fi
    if [ -n "${TP_CACHE:-}" ] && [ -f "$TP_CACHE/$2" ]; then
        cp "$TP_CACHE/$2" "$DL/$2"
        return
    fi
    curl -fsSL --connect-timeout 30 --retry 3 "$1" -o "$DL/$2.part"
    mv "$DL/$2.part" "$DL/$2"
}

build_mbedtls() {
    local file="mbedtls-${MBEDTLS_VER}.tar.bz2"
    local dir="$SRC/mbedtls-${MBEDTLS_VER}"
    dl "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-${MBEDTLS_VER}/$file" "$file"
    rm -rf "$dir"
    tar -C "$SRC" -xjf "$DL/$file"
    local cfg="$dir/include/mbedtls/mbedtls_config.h"
    # The same library on every target.  Entropy is the simulator's own
    # (net_posix.c: getrandom, or CryptGenRandom, as XP has no
    # BCryptGenRandom), and so is gmtime_r (XP's msvcrt has no gmtime_s).
    sed -i -e 's|^//#define MBEDTLS_NO_PLATFORM_ENTROPY|#define MBEDTLS_NO_PLATFORM_ENTROPY|' \
           -e 's|^//#define MBEDTLS_ENTROPY_HARDWARE_ALT|#define MBEDTLS_ENTROPY_HARDWARE_ALT|' \
           -e 's|^//#define MBEDTLS_PLATFORM_GMTIME_R_ALT|#define MBEDTLS_PLATFORM_GMTIME_R_ALT|' "$cfg"
    # No files (the CAs are read by the simulator), no sockets or timers
    # of the library's own (the simulator has both)
    for opt in MBEDTLS_FS_IO MBEDTLS_PSA_CRYPTO_STORAGE_C MBEDTLS_PSA_ITS_FILE_C \
               MBEDTLS_NET_C MBEDTLS_TIMING_C; do
        sed -i -E "s|^#define ($opt)\b.*|//#define \1|" "$cfg"
    done
    # mingw's snprintf is C99: drop the shims that call Vista's vsnprintf_s
    sed -i -e 's|^#define MBEDTLS_PLATFORM_HAS_NON_CONFORMING_SNPRINTF|//&|' \
           -e 's|^#define MBEDTLS_PLATFORM_HAS_NON_CONFORMING_VSNPRINTF|//&|' \
           "$dir/include/mbedtls/platform.h"
    local windows=""
    if [ "$TARGET" = win32 ]; then
        windows="WINDOWS_BUILD=1"
    fi
    make -C "$dir" -j"$(nproc)" lib CC="$CC" AR="$AR" $windows \
        CFLAGS="$CFLAGS_T -ffunction-sections -fdata-sections -I$dir/include" >/dev/null
    cp "$dir"/library/libmbed*.a "$INST/lib/"
    rm -rf "$INST/include/mbedtls" "$INST/include/psa"
    cp -r "$dir/include/mbedtls" "$dir/include/psa" "$INST/include/"
    echo "[mbedtls] $TARGET: libmbedtls libmbedx509 libmbedcrypto"
}

build_mbedtls
