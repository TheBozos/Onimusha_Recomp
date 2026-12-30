# Changelog

All notable changes for players. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.6.0] - 2026-12-30

An AppImage for the Steam Deck, which needs nothing installed, and updates that always reach the game you play.

### Added
- **An AppImage for the Steam Deck** and other Linux systems, `Onimusha_Recomp-<version>-x86_64.AppImage`: the Linux
  version with the compiler and everything else the build needs inside, so nothing has to be installed. It unpacks beside
  itself once, then opens the launcher; with `--play` it starts the game, for Steam's Gaming Mode (after an update it opens
  the launcher, whose Play builds the new version first). RecompLauncher can install the game from it too. It has not been
  tried on a real Steam Deck yet.

### Fixed
- After an update, the game could still be the previous version's: Onimusha Launcher's Play started the game built before the
  update until you pressed Rebuild now, and RecompLauncher did not build it again at all, so the update's fixes
  were missing. Play now builds the game again first (only what changed), and RecompLauncher rebuilds it after each
  update.
- On Linux, preparing the game on a PC with many CPU threads and little free memory could start more compilers than the
  memory holds and hardly get on. It now starts no more than fit.

## [0.5.0] - 2026-12-03

The port now runs on Linux too: a Linux download with the same launcher, built on your PC from your own disc. On Linux the game computes exactly what the Windows build does.

### Added
- **A Linux download**, `Onimusha_Recomp-<version>-linux.tar.gz`: the same launcher for Linux (`onimusha-launcher`), the code, the SDL3 and Dear ImGui sources and the same minimal FFmpeg as the Windows kit's, built for Linux. It builds the game with your system's compiler and Python; **Prepare the game** names the packages to install for your distribution when one is missing, and the Update button installs the next Linux release. Saves and settings are in `~/.local/share/onimusha-recomp`.
- RecompLauncher can install and run the Linux download too (`recomplauncher.json`: `kit/python3`, the system's, for the setup step; `game/onimusha` to play).

### Changed
- **BozoEngine 0.7.16** (was 0.7.0). For this game: the window's frame pacing keeps its schedule after a late frame and locks to the monitor's refresh rate more steadily, and the game and present threads run above other programs. The engine's float sine and cosine are now the same on every system (the Linux build's prerequisite). The deterministic reference runs (a 6,000-frame boot and a story leg) are byte-identical to 0.7.0's.

### Fixed
- The release zip no longer carries Python's bytecode cache (`source/tools/__pycache__`).

### Known limits
- The whole game was played through by a scripted test player (with cheats, and teleports where it could not find its way); a human playthrough with a controller is still to come.
- Linux was checked on Ubuntu 24.04 with software rendering and no sound device (the launcher's preparation, a short play, and reference runs identical to Windows); a real GPU, Wayland, sound and other distributions are not checked yet.

## [0.4.0] - 2026-12-01

RecompLauncher can now install, prepare and start the game, and the port builds on a released version of BozoEngine. The game itself plays the same.

### Added
- RecompLauncher support: releases carry a `recomplauncher.json`. [RecompLauncher](https://recomplauncher.com) checks the disc against the USA dump (SLUS-20018), prepares the game with the release's own build, starts it, shows the video settings (display mode, widescreen, frame rate, render scale, anti-aliasing, texture smoothing) on the game's page and backs up the memory cards. A game set up there keeps its saves, settings and logs in its `recompdata` folder.
- Preparing again without a disc image uses the one the earlier preparation kept in the game folder, so an update can be built after the original image was deleted.

### Changed
- **BozoEngine comes from its releases instead of a git submodule.** `cmake/bozo_engine.json` pins a release by version and SHA-256 (0.7.0), and configuring fetches it into `BozoEngine/` (`cmake/bozo_engine_fetch.cmake`, the scheme TMB_Recomp and SoulCaliburIII_Recomp use). A player's release still ships the engine's source in `source\BozoEngine` and builds offline; `release.ini` now stamps `engine_version`. To work on the engine and Onimusha together, point `BOZO_ENGINE_DIR` (or `oni_build.py --engine`) at a BozoEngine checkout.

### Known limits
- The whole game was played through by a scripted test player (with cheats, and teleports where it could not find its way); a human playthrough with a controller is still to come.
- Linux is not qualified; the release is Windows only.

## [0.3.1] - 2026-11-30

### Fixed
- Preparing a release unzipped by hand over an earlier one no longer fails with "manifest 'build.ninja' still dirty after 100 tries" (the bug Dark Cloud's port found, [DC_Recomp#60](https://github.com/TheBozos/DC_Recomp/issues/60)). The zip dates its files at the release's commit time, which an unzip west of UTC can place hours in the future; preparation now dates those files now. It also dates now every file that changed since the last preparation, so an update is always compiled in full even when its files are dated before the old build. The first preparation after this update builds everything again, once. The launcher's Update button was not affected.

### Known limits
- The whole game was played through by a scripted test player (with cheats, and teleports where it could not find its way); a human playthrough with a controller is still to come.
- Linux is not qualified; the release is Windows only.

## [0.3.0] - 2026-11-29

The 3D drawing, the game's own graphics packets and the sound drivers now run as native code written for them, instead of emulating the PS2's vector units and GPU packets or running the sound processor's compiled code. The picture and the sound are the same; a frame takes about half the work.

### Changed
- The 3D models and the characters' shadows are drawn natively from the game's own data instead of by emulating the PS2's vector unit: the same picture, about half the frame time.
- The last vector-unit program the game runs on the CPU side (POLYCALC, for the sword trails and other polygon effects) is native too.
- The graphics packets the game builds itself (sprites, the screen blur, rain and mist, hit sparks and dust, the pond, the hair's see-through parts) are read straight from the game's data instead of being decoded as PS2 GPU packets.
- The sound driver and the synthesizer behind the music, sound effects and voices are written natively instead of running as code compiled from the PS2's sound processor: the same sound, sample for sample.

### Known limits
- The whole game was played through by a scripted test player (with cheats, and teleports where it could not find its way); a human playthrough with a controller is still to come.
- Linux is not qualified; the release is Windows only.

## [0.2.0] - 2026-11-27

### Added
- Settings inside the game: in the OPTION screen (from the title, or SELECT in play), L1 / R1 turn to Graphics (display mode, resolution, render scale, anti-aliasing, texture filter, frame rate, widescreen), Cheats (and the room warp), Save States (ten slots) and Close Game, drawn like the game's own Options and driven by the pad. F2 keeps control rebinding and the profiler.

## [0.1.1] - 2026-11-25

The first release: Onimusha: Warlords (USA, SLUS-20018) as a native PC game, built on your PC from your own disc.

### Added
- The whole game, natively at 60 frames a second: the story from the forest cave to Fortinbras, the ending and the RESULT screen; the optional Dark Realm, the Bishamon Sword, the Great Armor and the twenty Fluorites; after the credits, Special Feature (the Special Trailer and the Oni Spirits mini-game, its twelve holy grounds) and Samanosuke EXTRA.
- The pre-rendered rooms and their animated backgrounds, the movies with their sound and the epilogue's captions, the characters drawn by the game's own microprograms with the rooms' depth and their shadows, the effects (the magic, the souls, the lock walls' mist, the Demon Gate's energy).
- The game's own saves on memory cards kept in `%APPDATA%\Onimusha_Recomp`, loaded from the title's LOAD GAME; the GAME CLEAR DATA and its unlocks; Easy mode after four game overs, as on the console.
- PC options in the settings window (F2): widescreen (a 16:9 zoom: the rooms are 4:3 pictures, so the top and bottom are cut; the menus stay 4:3), render scale, anti-aliasing, texture smoothing and upscaling, frame rates above 60, window size and full screen, rebindable controls and gamepads, save states (F5 / F7), screenshots (F12), fast forward (`).
- Cheats (F2, Cheats): infinite health, magic, souls and items, one-hit kills, a room warp.
- A sampling profiler (F2, Profiler), for reports of slow spots.

### Known limits
- The whole game was played through by a scripted test player (with cheats, and teleports where it could not find its way); a human playthrough with a controller is still to come.
- Linux is not qualified; the release is Windows only.
