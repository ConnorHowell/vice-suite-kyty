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

Tested on 2026-12-12 on the machine above, in the sandbox. "Works" means seen on screen or measured; the numbers are
from reading the game's memory while a virtual controller pressed the buttons.

Works:

- The menu, all six tabs, sub-menus, button prompts, toasts; settings and bookmarks survive a restart.
- The menu's movement: in a recording of what the overlay window put on screen while scrolling and changing tabs,
  all 352 pictures the menu drew arrived, each one whole. (Before the hand-over described under "Getting on
  screen" went in, 177 of 251 were caught half-drawn and a third of the menu's pictures never arrived.) The same
  check with toasts coming and going over the speedometer and the car moving: 550 pictures, none wrong.
- A clean clone and `kyty/install.sh`, then all three ways in: `start` (sandbox), `enable` (through the runner's
  per-game file) and `start --real-save`. The last two were run against a copy of a save, not a real one.
- The save-folder guard: the loader tells the normal save folder (also through a link) from a sandbox.
- **God mode.** Health never moved through two 50 m drops, an explosion at the character's feet, two minutes at five
  stars with officers firing from arm's length (290 hits stopped in 80 s), ten seconds on fire, 150 s under water
  and a fist fight. With god mode off the same explosion, a 40 m fall and the same dive kill, and the game respawns
  the character as usual. God mode does not stop an arrest.
- Fall protection without god mode: a 40 m fall with only "No fall damage" on, "Teleport up 50 m" with nothing on,
  and no-clip switched off 45 m up after ten seconds aloft.
- Player: infinite ammo (the counter stood still over 24 shots; without it it counts down), never wanted (took a
  live five-star level to zero and kept it there with police on the scene), set and clear wanted level, full
  restore, super jump (1.0 m without, about 4 m with), moon gravity (a 50 m fall takes 6.8 s instead of 2.9 s), max
  all money and reset all money (three accounts to their caps and to $0), max character stats, no-clip.
- Vehicles: the spawner, teleport to last spawned (puts you on the roof), speed boost (0 to about 160 km/h at
  once), boost power (15 m/s gives about 65 km/h; the top setting was not measured cleanly), vehicle jump (about
  10 m), instant stop (cut a jump short in mid-air), engine off and on, horn boost (L3: 0 to 133 km/h; nothing with
  the switch off), speedometer HUD. Seen once each and not repeated: repair vehicle (a crumpled rear end straight
  again, the game's "damaged" flag cleared) and auto repair car (bodywork intact after three boosts into obstacles).
- World: the four time presets, set hour, freeze time, time-lapse skies (five game hours in ten seconds), season
  (winter, spring, summer and autumn each changed the sky within twelve seconds), teleport forward 5 m, teleport up
  50 m, saved locations (save, then warp back to the metre), Quick GPS (76 destinations from the game's own map;
  warp across 4 km).
- Chaos: explode 10 m ahead with all 21 explosion types, explode nearby vehicles, meteor shower, spawn player clone.
- Settings: disable all active cheats (six on, then none), auto-restore active cheats (four cheats back on after a
  restart, the damage shield in place from the first second), close menu on spawn, the close-game hang fix (the patch goes in
  and the game starts and stops with it; stopping takes a quarter of a second here with or without it).
- Sounds: recorded from the audio output over the game's silent pause screen. A chime follows every switch flip at
  volume 100 %, half as loud at 50 %, none at 0 %.
- The game's own Load Game with the menu running: the cheats stay on and the shield holds on the first drop after.
- Frame rate at a quiet spot: 30.2 frames a second, every frame 33.4 ms apart, with no menu, with the menu loaded
  and closed, and with the menu open. The game's share of GPU time (the kernel's per-program figures) was 71 to 72 %
  with the menu and 77 to 80 % without.
- A session of 1 h 49 min with the menu in constant use: no crash, the emulator's memory between 529 and 576 MB
  from the first quarter of an hour on, the overlay window's at 25 MB, 91 threads throughout.

Does not work here, or could not be shown to:

- **Super sprint** changes nothing: a sprint is 20 to 22 km/h with it and without it.
- **Next weather** changes nothing: the game's weather state and the sky stayed the same over eight presses. The
  season choice does change the weather.
- **Vehicle god mode** does not hold against explosions: two at the car and the engine is destroyed and the car
  burns, with it on as with it off. A boost at the top setting into a tree with it on wrecked the front and threw
  the driver out.
- **Vehicle shockwave** and **black hole vehicles** mostly miss. The shockwave reports 24 vehicles launched; three
  flew, and a truck beside the character stayed put. The black hole gathered nothing in two tries. Both take the
  first vehicles in the game's own list that are in range, not the nearest (upstream's code, unchanged), and most of
  those did not react. "Explode nearby vehicles" picks the same way: blasts down the road, the truck alongside
  untouched.
- Teleport to nearest car: one try, and it put the character on a road with no car there.
- Visual clean-up: all four switches write their patches, and none made a difference that could be measured. The
  corners of the picture are as bright with "No vignette" on as off, and a fast camera pan is as sharp with "No
  motion blur" off as on. Depth of field and lens flare were not judged.
- Unlimited stamina and "Replace previous spawn": no difference between on and off in the tests (36 s of sprinting
  at the same speed either way; one spawned car standing after nine spawns either way).
- No money decrease: the patch goes in; nothing was bought or fined while it was on, so it is not verified.

Known problems of the port:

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
- If the overlay window's process dies the menu goes on working unseen; it comes back with the next start.
- The board's "GPU busy" sensor read 81 to 86 % with the menu loaded and 53 to 61 % without, at the same spot and
  frame rate, in every reading (nine with, five without, over several starts), and the same after the overlay
  window was closed. The kernel's per-program GPU time
  does not show it (see above) and the cause is not known. Whether the menu costs frames where the GPU is the limit
  has not been measured.

Not tested: character switch (the test save offers none), the vehicle tracker items (no car with a tracker came
up), "Unlock stuck weather" and the stuck-weather fix (the weather was not stuck), flip upright (only pressed on a
car that stood upright).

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
   of the menu is showing. The menu redraws a card in place (clear, then draw), so it marks every redraw in the
   file's header: a counter is odd from the first write to the last. `vs-overlay` copies the picture only while the
   counter is even, throws the copy away if the counter moved meanwhile, and scales from its copy, and only the
   parts that changed. A half-drawn menu never reaches the screen.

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

After a merge, look at three things: new drawing code in `src/overlay/` (under `VS_KYTY` each element's draw starts
with `KytyClearCard()` and ends with `KytyDrawn()`, with no way out in between), new system calls in
`src/core/Runtime.cpp` (each needs a host version), and whether the game version in `src/game/Offsets.h` moved.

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
