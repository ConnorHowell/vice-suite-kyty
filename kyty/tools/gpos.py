#!/usr/bin/env python3
"""gpos.py [blips|wp]  -> where the player is in GTA VI (PPSA38500 01.002.001) running under KytyPS5-Native; with
"blips", also the game's active map blips; with "wp", the map marker (waypoint) if one is set. Read-only: reads the emulator's memory through /proc/PID/mem (run as root).

The offsets and the entity layout come from Vice Suite by voidgrain (https://github.com/voidgrain/vice-suite), which
builds on basic-menu-src by XeMo (https://github.com/insertwhatever/basic-menu-src). Licensed CC BY-NC-SA 4.0 like
Vice Suite (https://creativecommons.org/licenses/by-nc-sa/4.0/): credit both, non-commercial, share alike."""
import os, struct, subprocess, sys

BASE = 0x900000000            # where Kyty maps eboot.bin (image size 0xE7C8000)
LOCAL_PLAYER_PED = 0xDCDBCB0  # ped*
LOCAL_PLAYER_VEH = 0xDCEBCE0  # vehicle*
GAME_CLOCK = 0xDCEC6D0        # int[8]: wday, day, month, year, hour, min, sec, ms
GAME_STATE = 0xAD94BA0        # u32, 0x30003 in free roam
BLIP_POOL = 0xE769488         # fwPool<CBlip>*
WAYPOINT_MGR = 0xAFAB588      # CWaypointMgr*, active CBlip* at +0x8

pid = int(subprocess.check_output(['pgrep', '-x', 'kyty_emulator']).split()[0])
mem = os.open('/proc/%d/mem' % pid, os.O_RDONLY)

def rd(addr, n):
    return os.pread(mem, n, addr)

def u64(a): return struct.unpack('<Q', rd(a, 8))[0]
def u32(a): return struct.unpack('<I', rd(a, 4))[0]

def world_pos(ent):
    b = rd(ent + 0x70, 16)
    lx, ly, z, sx, sy = struct.unpack('<fffhh', b)
    return sx * 32.0 + lx, sy * 32.0 + ly, z

def main():
    ped = u64(BASE + LOCAL_PLAYER_PED)
    veh = u64(BASE + LOCAL_PLAYER_VEH)
    clock = struct.unpack('<8i', rd(BASE + GAME_CLOCK, 32))
    print('pid %d  state 0x%x  game clock %02d:%02d' % (pid, u32(BASE + GAME_STATE), clock[4], clock[5]))
    if not ped:
        print('no player ped yet'); return
    x, y, z = world_pos(ped)
    fx, fy = struct.unpack('<ff', rd(ped + 0x50, 8))
    print('ped 0x%x  handle 0x%x  type %d  pos %.1f %.1f %.1f  facing %.2f %.2f' % (ped, u32(ped + 0x9C), rd(ped + 0x30, 1)[0], x, y, z, fx, fy))
    if veh:
        vx, vy, vz = world_pos(veh)
        print('veh 0x%x  pos %.1f %.1f %.1f' % (veh, vx, vy, vz))
    if len(sys.argv) > 1 and sys.argv[1] == 'wp':
        mgr = u64(BASE + WAYPOINT_MGR)
        blip = u64(mgr + 8) if mgr else 0
        if blip:
            print('waypoint %.1f %.1f %.1f' % struct.unpack('<fff', rd(blip + 0xD0, 12)))
        else:
            print('no waypoint set')
    if len(sys.argv) > 1 and sys.argv[1] == 'blips':
        pool = u64(BASE + BLIP_POOL)
        arr, stride, cap = u64(pool), u32(pool + 8), u32(pool + 0xC)
        flags, mask = u64(pool + 0x20), u32(pool + 0x28)
        print('blip pool: stride 0x%x, capacity %d' % (stride, cap))
        fl = struct.unpack('<%dI' % cap, rd(flags, 4 * cap))
        for i in range(cap):
            if (~fl[i] & mask) & 0xFFFFFFFF: continue
            b = rd(arr + i * stride, 0x118)
            bx, by, bz = struct.unpack_from('<fff', b, 0xD0)
            print('blip %4d  %9.1f %9.1f %7.1f  style 0x%08x  colour 0x%08x' % (i, bx, by, bz, struct.unpack_from('<I', b, 0x100)[0], struct.unpack_from('<I', b, 0xF0)[0]))

main()
