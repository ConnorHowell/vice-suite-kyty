#!/bin/bash
# kyty/install.sh [--uninstall]
#
# Builds Vice Suite for KytyPS5-Native and installs it for the current user. No root needed.
#
#   ~/.local/share/vice-suite-kyty/   the menu, its loader library, the overlay window, the launcher, the sandbox
#   ~/.local/bin/vice-suite-kyty      a link to the launcher
#
# VICE_SUITE_HOME and VICE_SUITE_BIN move the two. --uninstall removes the programs and the link and turns
# "enable" off; the sandbox (your sandbox saves and the menu's settings) is left where it is.
set -eu
HERE=$(dirname "$(readlink -f "$0")")
ROOT=$(dirname "$HERE")
PREFIX=${VICE_SUITE_HOME:-${XDG_DATA_HOME:-$HOME/.local/share}/vice-suite-kyty}
BIN=${VICE_SUITE_BIN:-$HOME/.local/bin}
PROGRAMS="vice_suite.elf libvs-kyty.so vs-overlay vice-suite-kyty"

if [ "${1:-}" = --uninstall ]; then
	[ -x "$PREFIX/vice-suite-kyty" ] && "$PREFIX/vice-suite-kyty" disable || true
	for f in $PROGRAMS; do rm -f -- "$PREFIX/$f"; done
	rm -f -- "$PREFIX/tools/gpos.py" "$PREFIX/tools/kwarp.sh" "$PREFIX/VERSION"
	rmdir "$PREFIX/tools" 2>/dev/null || true
	[ -L "$BIN/vice-suite-kyty" ] && rm -f -- "$BIN/vice-suite-kyty"
	echo "removed. Left in place: $PREFIX/sandbox (sandbox saves, menu settings), if you had one."
	exit 0
fi

missing=
for tool in clang++ ld.lld make gcc; do command -v "$tool" > /dev/null || missing="$missing $tool"; done
printf '#include <X11/Xlib.h>\n#include <X11/extensions/Xfixes.h>\nint main(void){return 0;}\n' |
	gcc -x c - -o /dev/null -lX11 -lXfixes 2> /dev/null || missing="$missing libX11/libXfixes(headers)"
if [ -n "$missing" ]; then
	echo "missing:$missing"
	echo "  Arch / CachyOS:  sudo pacman -S --needed clang lld make gcc libx11 libxfixes"
	echo "  Fedora:          sudo dnf install clang lld make gcc libX11-devel libXfixes-devel"
	echo "  Debian / Ubuntu: sudo apt install clang lld make gcc libx11-dev libxfixes-dev"
	exit 1
fi

echo "building the menu (make KYTY=1) ..."
# the Makefile does not track header changes: always from clean objects
rm -rf -- "$ROOT/build/obj"
make -C "$ROOT" KYTY=1 build/version_gen.h build/vice_suite.elf -j"$(nproc)" > "$ROOT/build-kyty.log" 2>&1 ||
	{ tail -n 30 "$ROOT/build-kyty.log"; echo "build failed: see $ROOT/build-kyty.log"; exit 1; }
echo "building the loader library and the overlay window ..."
gcc -O2 -Wall -shared -fPIC -o "$HERE/libvs-kyty.so" "$HERE/vs-preload.c" -lpthread -ldl
gcc -O2 -Wall -o "$HERE/vs-overlay" "$HERE/vs-overlay.c" -lX11 -lXfixes

mkdir -p "$PREFIX/tools" "$BIN"
install -m 644 "$ROOT/build/vice_suite.elf" "$PREFIX/vice_suite.elf"
install -m 755 "$HERE/libvs-kyty.so" "$HERE/vs-overlay" "$HERE/vice-suite-kyty" "$PREFIX/"
install -m 644 "$HERE/tools/gpos.py" "$HERE/tools/kwarp.sh" "$PREFIX/tools/"
sed -n 's/.*VICE_SUITE_VERSION "\(.*\)"/\1/p' "$ROOT/build/version_gen.h" > "$PREFIX/VERSION"
ln -sf "$PREFIX/vice-suite-kyty" "$BIN/vice-suite-kyty"

echo
echo "installed Vice Suite $(cat "$PREFIX/VERSION") in $PREFIX"
case ":$PATH:" in *":$BIN:"*) cmd=vice-suite-kyty ;; *) cmd=$BIN/vice-suite-kyty ;; esac
echo "  $cmd start /path/to/PPSA38500     play in the sandbox, menu loaded (R3 + D-Pad Right opens it)"
echo "  $cmd stop"
echo "  $cmd enable                       load the menu in the game's normal starts too (your real save)"
command -v kytyps5-run > /dev/null || echo "note: kytyps5-run (the KytyPS5-Native package's runner) is not installed: see '$cmd env'"
