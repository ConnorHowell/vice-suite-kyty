#!/bin/bash
# kwarp.sh X Y Z   (as root, on the board)  -> moves the player in GTA VI (PPSA38500 01.002.001) running under
# KytyPS5-Native to world position X Y Z. For test saves only: it stops the game for a moment with gdb and calls the
# game's own "set transform" routine on the game thread that reads the pad, the way Vice Suite does it on a PS5
# (fall protection first, then the move under the physics lock). On foot only: it moves the ped, not a vehicle.
#
# Method and offsets from Vice Suite by voidgrain (https://github.com/voidgrain/vice-suite), which builds on
# basic-menu-src by XeMo (https://github.com/insertwhatever/basic-menu-src). Licensed CC BY-NC-SA 4.0 like Vice Suite
# (https://creativecommons.org/licenses/by-nc-sa/4.0/): credit both, non-commercial, share alike.
set -u
X="$1"; Y="$2"; Z="$3"
PID=$(pgrep -x kyty_emulator | head -n1) || { echo "the game is not running"; exit 1; }
read -r SX SY LX LY <<<"$(python3 -c "
import math,sys
x,y=float(sys.argv[1]),float(sys.argv[2])
sx,sy=math.floor(x/32.0),math.floor(y/32.0)
print(sx,sy,repr(x-sx*32.0),repr(y-sy*32.0))" "$X" "$Y")"
C=$(mktemp /tmp/kwarp.XXXXXX.gdb)
cat > "$C" <<G
set pagination off
set confirm off
set language c
handle all nostop noprint pass
set \$base = 0x900000000UL
set \$hle = *(unsigned long*)(\$base + 0xA3EA780)
printf "pad read routine at 0x%lx\n", \$hle
tbreak *\$hle
continue
set \$ped = *(unsigned long*)(\$base + 0xDCDBCB0)
set \$veh = *(unsigned long*)(\$base + 0xDCEBCE0)
printf "on the pad thread; ped 0x%lx veh 0x%lx type %d\n", \$ped, \$veh, *(unsigned char*)(\$ped + 0x30)
set \$oldrsp = (unsigned long)\$rsp
set \$buf = ((unsigned long)\$rsp - 0x300) & ~0xfUL
set \$i = 0
while \$i < 8
  set {unsigned long}(\$buf + 8 * \$i) = {unsigned long}(\$ped + 0x40 + 8 * \$i)
  set \$i = \$i + 1
end
set {float}(\$buf + 0x30) = $LX
set {float}(\$buf + 0x34) = $LY
set {float}(\$buf + 0x38) = $Z
set {short}(\$buf + 0x3C) = $SX
set {short}(\$buf + 0x3E) = $SY
set \$rsp = (void*)(\$buf - 0x100)
call ((void (*)(void*, unsigned int, int))(\$base + 0x1FD29E0))((void*)\$ped, 0x419, 1)
call ((void (*)(void*))(\$base + 0x1050))((void*)(\$base + 0xE6B6F10))
set \$vt = *(unsigned long*)\$ped
call ((void (*)(void*, void*, int, int, int))(*(unsigned long*)(\$vt + 0x178)))((void*)\$ped, (void*)\$buf, 1, 1, 0)
call ((void (*)(void*))(\$base + 0x1000))((void*)(\$base + 0xE6B6F10))
set \$rsp = (void*)\$oldrsp
printf "moved\n"
detach
quit
G
timeout -s INT 45 gdb -q -batch -iex "set debuginfod enabled off" -iex "set auto-load off" -iex "set auto-solib-add off" -p "$PID" -x "$C" 2>&1 | grep -v -E '^\[New LWP|^\[Thread debugging|^Using host libthread|^warning: .*(debug|symbol|No such file)|^$|Download failed|^Reading symbols|^\(No debugging' | tail -25
rm -f "$C"
