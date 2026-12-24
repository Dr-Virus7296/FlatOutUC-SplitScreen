# FlatOut: Ultimate Carnage — Split Screen & Multiscreen

**English** | [Русский](README.ru.md)

A community patch that adds **local multiplayer for 2–4 players** to *FlatOut: Ultimate Carnage* (PC):

- **Split screen** — everybody on one monitor (2 players: top / bottom, 3–4 players: quarters).
- **Multiscreen** — each player's view on its own monitor (2 monitors).

It works as a `d3d9.dll` proxy placed next to the game. **`Fouc.exe` on disk is never modified**, and no game scripts or assets are shipped or replaced: all changes are made in memory while the game runs.

> Status: experimental community project. Reports with `multiscreen.log` attached are very welcome (see [Troubleshooting](#troubleshooting)).

## Community forks

- **[FlatOutUC-SplitScreen-DXVK](https://github.com/Nate1562/FlatOutUC-SplitScreen-DXVK)** by Nate1562  
  Improved performance at high resolutions (especially 4K with 4 players) using DXVK + LAA support.

## Features

**Players and controllers**
- 2, 3 or 4 local players in a dedicated split screen lobby (main menu → *Split screen*).
- Each player presses his own "+" button with **his own controller** (Enter on the keyboard, A on a gamepad). That controller is his for the race.
- Keyboard + gamepads in any mix, including a second keyboard layout for player 2. The controller setup menu gets a second column with separate keys for player 2.
- After a race (or when a race is aborted) the game returns to the same lobby.

**Screen layouts**
- One screen: 2 players = top / bottom, 3–4 players = quarters.
- Multiscreen (2 monitors): player 1 on monitor 1, player 2 on monitor 2; player 3 goes to the monitor chosen when he is added, player 4 to the other one. A monitor with two players is split top / bottom.
- Works in windowed and (via a borderless window) full screen. If Windows is in *Duplicate* mode the patch can switch to *Extend* and switches back on exit.
- Every view has its own post effects (HDR adaptation, bloom, motion blur), speed blur, HUD particles (nitro flames) and "back on track" fade, so one player's effects do not leak into another player's view.

**Game modes and options**
- Race, derby and pong in split screen; a **BOTS** option (off, 1…10) in the race options.
- Players 3 and 4 get the drivers of bots that are left out of the race.
- Minimap in derby for players with the half-screen HUD (configurable).

**Music**
- Music playlists can be loaded **from the game folder, without repacking the BFS archives**: put `playlist_title.bed`, `playlist_ingame.bed` and/or `playlist_stunt.bed` into `data/music/` in the game folder. If a file is there, the game uses it; if not, it reads the playlist from its BFS archive as usual. (Controlled by `ScriptOverride`.)

**Sound**
- One sound listener per view (up to 4), so every player hears the cars near his own camera.
- Every human car plays its engine in its own sound channel group, so 3–4 engines are all audible.

## Requirements

- *FlatOut: Ultimate Carnage* for PC with the **original, unpatched `Fouc.exe`**. If the executable differs, the patch is not applied and a message box says so.
- Windows with Direct3D 9 (the game itself).
- For multiscreen: two monitors.

## Installation

Download the latest release zip from the **Releases** page (it contains `d3d9.dll`, `multiscreen.ini` and `data/splitscreen/`; the DLL is built from `source/` and is not stored in the repository). Then:

1. Copy `d3d9.dll` into the game folder (next to `Fouc.exe`). `multiscreen.ini` is **optional**: the patch never creates it, and without it every option has the default value listed below. Copy it (next to `Fouc.exe` too) only if you want to change something.
2. Copy the folder `data/splitscreen/` into the game's `data/` folder, so that these files exist:
   - `data/splitscreen/lobby.bed`
   - `data/splitscreen/splitscreen.patch`
3. Start the game and choose **Split screen** in the main menu. With two or more monitors the game asks whether each player should get his own monitor (multiscreen) or share one screen.

To uninstall delete `d3d9.dll`, `multiscreen.ini` (if you copied it) and `data/splitscreen/`. The game itself is left untouched.

## Configuration (`multiscreen.ini`, optional)

The file is only read, never written. A missing file or a missing option means the default from the table; the file must be in the game's working folder (next to `Fouc.exe`).

| Option | Default | Meaning |
|---|---|---|
| `Borderless` | `2` | `2` = with 2+ monitors run the game as a borderless window (lets player 2 be shown on the GPU at full resolution); `1` = always; `0` = never (then a slower copy path is used). |
| `Player2Width` | `0` | Width of player 2's picture on the slower copy path only; `0` = full size. |
| `Player2Background` | empty | Picture for the idle screen of monitor 2 in the lobby (`.tga` / `.bmp`, 24/32 bit, path relative to the game folder). Empty = look for `multiscreen_bg.tga/.bmp`, else a built-in background; `none` = built-in only. |
| `ScriptOverride` | `1` | `1` = the script additions of the patch are applied while the game loads its scripts, and loose music playlists from `data/music/` are used; `0` = all of this is off and the game uses its scripts and playlists as they are. |
| `SplitMap` | `15` | Derby minimap for players with the half-screen HUD (bits: 1 = P1, 2 = P2, 4 = P3, 8 = P4). |
| `AudioListeners` | `4` | Sound listeners = cameras of players 1…n (1–4). |
| `DriverLooks` | `1` | Players 3 and 4 get drivers of bots that are left out. |
| `PostFxPerView` | `1` | Own post-effect history per view. |
| `QuarterSplitHud` | `1` | Split-screen HUD in every quarter with 3–4 players on one screen. |
| `BlurPerView` | `1` | Speed blur follows each view's own player. |
| `HudFxFix` | `1` | HUD particles (nitro flames) appear in their own player's view. |
| `FadeFix` | `1` | The "back on track" black flash only in that player's view. |
| `EngineGroups` | `1` | Every human car has its own engine sound group. |
| `SplitEngineDsp` | `0` | `0` = no engine effect DSP in split screen; `2` = old behaviour. |
| `SoundLog` | `0` | `1` = write a sound report to `multiscreen.log` during races with 2+ players. |
| `DebugKeys` | `0` | `1` = test keys in a race (F9: FMOD listener count, F10: bypass of engine DSPs). |

## Repository layout

```
multiscreen.ini               settings, see above (optional in the game folder)
data/splitscreen/
    lobby.bed                 the split screen lobby (Lua script of the game's script engine)
    splitscreen.patch         the additions to the game's own scripts (generated, see tools/)
source/
    build_dll.py              builds d3d9.dll
    src/                      C (diag.c, loader.c) and assembly (payload.s, thunks.s) sources
tools/
    build_patch.py            builds data/splitscreen/splitscreen.patch
    append/*.bed              the editable sources of the script additions, one file per game script
```

### What is `tools/`?

The game's menus are Lua scripts. Instead of shipping modified copies of them, the patch **appends** its own code to the end of the original scripts while the game loads them (the DLL does this in memory, nothing is written to the game's files). Because nothing of the original text is searched or changed, an addition always applies, whatever else is in the script.

- `tools/append/<script>.bed` — the source of the addition for one original script (`main`, `mainmenu`, `multiplayermenu`, `optionsmenu`, `singleplayermenu`, `singleracemenu`). This is where you edit.
- `tools/build_patch.py` — packs all of them into `data/splitscreen/splitscreen.patch`, the single file that `d3d9.dll` reads.

After editing anything in `tools/append/`, run `python3 tools/build_patch.py` and copy the new `splitscreen.patch` to the game.

## Building

Linux (or WSL) with `gcc` (32-bit support, `-m32`), binutils (`as`, `ld`, `objcopy`, `nm`) and Python 3. No Windows toolchain is needed.

```sh
python3 tools/build_patch.py            # regenerates data/splitscreen/splitscreen.patch
cd source && python3 build_dll.py d3d9.dll
```

The output file must be named `d3d9.dll` (the name is written into the DLL's export table); the result is in `source/out/`. `DIAG=1 python3 build_dll.py d3d9.dll` builds a version with extra diagnostics.

## How it works (short)

- `d3d9.dll` forwards `Direct3DCreate9` to the real system DLL and hooks the Direct3D 9 device: each player's view is rendered whole and composed into its screen area or into its own render target / swap chain on the second monitor.
- Small, verified byte patches and hooks in `Fouc.exe` memory take care of cameras, HUD, input devices, post effects and sound. Every patched place is checked first; if the executable is not the expected original nothing is changed.
- New functions are exposed to the game's Lua scripts through the `Input` table (monitor count, player claims of controllers, lobby input, and so on).

## Troubleshooting

- The patch writes **`multiscreen.log`** next to `Fouc.exe`. Please attach it to bug reports, together with the resolution, number and arrangement of monitors, and whether Windows is in *Extend* or *Duplicate* mode.
- A message "Fouc.exe differs from the expected original" means the executable is not the unpatched original that this build was made for.
- No second window / picture on monitor 2: check `Borderless` in `multiscreen.ini` and the log.

## Legal

This is an unofficial fan modification. It contains no code or assets of the game; you need your own copy of *FlatOut: Ultimate Carnage*. Not affiliated with or endorsed by the game's developers or publishers. Add a license file of your choice (for example MIT) before publishing.

