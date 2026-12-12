# Vice Suite for KytyPS5-Native

This fork runs [Vice Suite](https://github.com/voidgrain/vice-suite) in *Grand Theft Auto VI*
(PPSA38500 01.002.001) played on Linux with [KytyPS5-Native](https://github.com/MastaG/KytyPS5-Native), instead of
on a PS5. Same menu, same features, same controls; what differs is how it gets into the game and how it reaches the
screen.

It plays in a **sandbox** by default: a save folder of its own, so nothing you do with the menu reaches the save you
care about.

**Credits and licence.** Vice Suite is by [voidgrain](https://github.com/voidgrain/vice-suite) and builds on
[basic-menu-src](https://github.com/insertwhatever/basic-menu-src) by XeMo. All of the menu is their work; this fork
adds the pieces under `kyty/` and a handful of `#ifdef VS_KYTY` blocks. Everything here is
[CC BY-NC-SA 4.0](LICENSE) like Vice Suite: credit both authors, no commercial use, share alike.
Offline story mode only, as upstream says.

**State:** first working version. Tested on one machine: an AMD BC-250 running CachyOS, the `kytyps5-native-git`
package (r5075) with its `kytyps5-run` runner, Steam Gaming Mode (gamescope 3.17), a 2560x1440 SDR screen.
Not tested with any other launcher or compositor. See [what works](#what-works-and-what-does-not).

## What you need

- Your own copy of the game, version 01.002.001, playing on KytyPS5-Native.
- The KytyPS5-Native package's runner, `kytyps5-run` (the launcher here starts the game through it).
- A gamescope session (Steam Gaming Mode): the menu is shown in a window gamescope puts over the game.
- To build: `clang`, `lld`, `make`, `gcc` and the X11 and Xfixes headers. `install.sh` checks and tells you the
  package names. No root is needed to build, install or play.

## Install

```bash
git clone https://github.com/ConnorHowell/vice-suite-kyty.git
```

```bash
vice-suite-kyty/kyty/install.sh
```

That builds the menu, a small loader library and the overlay window, and puts them in
`~/.local/share/vice-suite-kyty/` with a `vice-suite-kyty` command in `~/.local/bin/`.
`kyty/install.sh --uninstall` removes them again (your sandbox saves stay).

## Play

```bash
vice-suite-kyty start /path/to/PPSA38500
```

The path (the game's folder or `.zar`) is remembered, so later it is just `vice-suite-kyty start`.
Steam is unloaded while the game runs, as with any `kytyps5-run` start, and comes back when it ends.
The menu loads after about 20 seconds of play and says hello in the corner.

| On the pad | |
|---|---|
| **R3 + D-Pad Right** | open or close the menu |
| **R3 + D-Pad Left** | Quick GPS |
| L1 / R1, D-Pad, Cross, Circle | tabs, move, select, back |

| Command | |
|---|---|
| `vice-suite-kyty start` | play in the sandbox, carrying on with the sandbox's own save |
| `vice-suite-kyty start --save main` | first replace the sandbox save with a fresh copy of your real save (which is only read) |
| `vice-suite-kyty start --save FOLDER` | start from a copy of the save set in FOLDER |
| `vice-suite-kyty start --no-menu` | the sandbox without the menu |
| `vice-suite-kyty stop` / `status` | |

The sandbox lives in `~/.local/share/vice-suite-kyty/sandbox/`: its save, the five most recent sandbox saves it
replaced (`old-saves/`), logs, and the menu's settings (`share/KytyPS5-Native/ViceSuite/`).

### On your real save

If you want the menu in the game's normal starts (from Steam), on the save you actually play:

```bash
vice-suite-kyty enable
```

This adds a marked block to `~/.config/KytyPS5-Native/env/PPSA38500`, the runner's per-game environment file.
The game autosaves, so what you do with the menu stays in that save. `vice-suite-kyty disable` takes the block out.
`vice-suite-kyty start --real-save` does the same for one run.

### With another launcher

`vice-suite-kyty env` prints the four environment variables that make the emulator load the menu
(`LD_PRELOAD` and three paths). Give them to `kyty_emulator` however your launcher sets variables. The loader does
nothing in any other program, and stays out of any other game or game version. It refuses a game that runs on
`~/.local/share/KytyPS5-Native/data` unless `VICE_SUITE_ALLOW_MAIN_SAVE=1` is set too. Only the package's runner
has been tried.

If the menu does not turn up, `vice-suite-kyty status` shows the end of the loader's log (`loader.log`, beside the
menu's own `vice_suite.log`), which says how far it got and why it stopped.

## What works and what does not

Tested on 2026-12-12 on the machine above. "Works" means seen on screen or measured.

Works:

- The menu, all six tabs, sub-menus, button prompts, toasts; settings and bookmarks survive a restart.
- Wanted level (set to three stars, cleared), time of day, vehicle spawner, Quick GPS (76 destinations from the
  game's own map; warp across 4 km), teleport, saved locations (save and warp), no-clip.
- The code patches (infinite ammo, no money decrease) are written into the game and logged as applied.
- A clean clone and `kyty/install.sh`, then all three ways in: `start` (sandbox), `enable` (through the runner's
  per-game file) and `start --real-save`. The last two were run against a copy of a save, not a real one.
- The save-folder guard: the loader tells the normal save folder (also through a link) from a sandbox.
- God mode: two 50 m drops and an explosion at the character's feet, on their feet afterwards with full health.
- Fall protection without god mode: a 40 m fall with only "No fall damage" on, "Teleport up 50 m" with nothing on,
  and no-clip switched off 45 m up after ten seconds aloft.
- With everything off the same explosion and a 40 m fall still kill, and the game respawns the character as usual.

Known problems:

- **After loading, teleports do nothing until the character has taken a step.** Push the stick once first.
- God mode and the fall protection work differently here than upstream (see "The damage shield" below). While the
  shield is up nothing that goes through the game's damage routine reaches the character. With only a fall cheat on
  ("No fall damage", moon gravity, super jump, the few seconds after a teleport) it is up while the character falls
  and for 1.5 s after; with no-clip, all the time no-clip is on. In those windows it stops every kind of hit, not
  just the landing.
- God mode: upstream pulls the player back to "alive" when a death gets through. Under the emulator that left the
  game looping on the "wasted" screen, so this build lets such a death finish (`TickGodMode`). With the shield no
  death got through in the tests.
- No fade in or out and no blur behind the panel; the opacity setting does nothing (the panel is solid).
- A Steam screenshot shows the game without the menu.

Not tested: god mode against gunfire, melee, fire and drowning, everything that needs a vehicle (repair, vehicle
god mode, trackers, horn boost, speedometer), most of the Chaos tab, seasons and weather, the visual clean-up
patches, the menu's sounds.

## How it works

1. **Getting in.** `kyty/vs-preload.c` builds `libvs-kyty.so`, which the emulator loads itself (`LD_PRELOAD`).
   Once the game has been in play for a while it maps `vice_suite.elf` into the emulator, fills in the two tables
   the menu reads and points the game's pad-read import at the menu's entry, the job upstream's PS5 loader does over
   the network. From there the menu runs inside the game as on a console. No root and no debugger are involved.
2. **System calls.** There is no PS5 kernel under the emulator, so the menu's few calls (memory, clock, files) go to
   the host C library through a table (`src/core/Runtime.cpp`).
3. **Getting on screen.** KytyPS5-Native's GPU path never shows what a program writes into the game's display
   buffers. The menu draws into a shared memory file of the same layout instead, and `kyty/vs-overlay.c` shows it in
   a window that gamescope composites over the game, scaled to the screen. The window exists only while something
   of the menu is showing.

4. **The damage shield.** Upstream's god mode and fall protection set flags on the character and refill health
   every frame. Under the emulator that did not stop a long drop: the landing came through the game's damage
   routine as one 6000-point hit and the character was dead two frames later, flags or not. Here the entry of that
   routine is pointed at a few instructions in the menu (`DamageShieldStub` in `src/game/EnginePlayer.cpp`) that
   return at once when the victim is the player and protection is wanted, and carry on into the routine for
   everyone else. The game's code is changed in memory the first time protection is wanted, only if the routine's
   first bytes are the expected ones; nothing on disk is touched.

The addresses the loader needs are the ones upstream's `src/game/Offsets.h` documents for 01.002.001. A new game
version needs upstream's new offsets, the handful repeated at the top of `kyty/vs-preload.c`, and the damage
routine's address (`ApplyPedDamage`, the one offset in that file that is not upstream's).

`kyty/tools/` holds two helpers for testing, a position reader and a teleport (`vice-suite-kyty where`, `warp X Y Z`).
Unlike everything else they attach to the emulator from outside and need root and gdb.

## Keeping up with upstream

`main` here is upstream's `main` with the port as a few commits on top. Every change to upstream's files is inside
`#ifdef VS_KYTY`, and everything else is in `kyty/` and this file, so merges are small:

```bash
git remote add upstream https://github.com/voidgrain/vice-suite.git
```

```bash
git fetch upstream && git merge upstream/main
```

```bash
kyty/install.sh
```

After a merge, look at three things: new drawing code in `src/overlay/` (each element needs its clear-before-draw
under `VS_KYTY`), new system calls in `src/core/Runtime.cpp` (each needs a host version), and whether the game
version in `src/game/Offsets.h` moved.

## What changed against upstream

| File | Change (all under `VS_KYTY`) |
|---|---|
| `Makefile` | `KYTY=1` adds `-DVS_KYTY` and `-kyty` to the version |
| `src/core/Runtime.h`, `Runtime.cpp` | `g_kytyHost`; host versions of mmap, clock and the file calls; memory query for the emulator |
| `src/main.cpp` | game image range taken from the loader; main loop sleeps 2 ms |
| `src/overlay/Overlay.cpp`, `OverlayInternal.h` | the shared overlay buffer, live-element bookkeeping, premultiplied alpha, no HDR probe |
| `src/overlay/PanelRenderer.cpp`, `QuickGpsRenderer.cpp`, `HudRenderer.cpp` | clear before each draw, no fades, no blur |
| `src/game/EnginePlayer.cpp` | the damage shield for god mode and the fall cheats; god mode leaves a death that has begun alone |
| `src/game/EngineCore.cpp`, `EngineInternal.h`, `Offsets.h` | the shield's tick and the address of the game's damage routine |
| `kyty/` | new: loader library, overlay window, launcher, installer, test tools |
