# Miner Dig Deep for PS Vita

Unofficial fan-made port of *Miner Dig Deep* (Xbox Live Indie Games) to the PS Vita. **No game files are included**: you
need your own copy of the game. Not affiliated with or endorsed by the game's developers.

## New features
- Plays the Xbox 360 version from your own game file; the Vita converts it on the first start.
- Optional extra: the Steam (PC) version, started from the Steam button on the LiveArea page.
- LiveArea: the game's title art on the start button and a small Steam button at the bottom right.
- Saving no longer runs on the game thread (in the source; not yet measured on the Vita).

## What you need
- A PS Vita with HENkaku / Ensō (tested on firmware 3.65, one Vita).
- `libshacccg.suprx` in `ur0:data/` (the usual shader compiler file many homebrew need; the
  [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases) app installs it).
- Your own Xbox 360 copy of Miner Dig Deep: the file `246447906ABC96AE73DA27729287EDBC1531E4A958` (about 10 MB). On an
  Xbox 360 drive it is under `Content/<profile>/584E07D2/00000002/`.
- About 30 MB free on `ux0:`.

## Install and play
1. Install `MinerDigDeepVita-00.04.vpk` (from the Releases page) with VitaShell.
2. Copy `246447906ABC96AE73DA27729287EDBC1531E4A958` to `ux0:data/MinerDigDeepVita/` (create the folder). No renaming
   needed.
3. Start the game. The first start converts your file on the Vita (about half a minute, progress bar shown; do not power
   off). Later starts go straight to the game.

If the screen says **Game file not found**, check the folder and the file name. **Conversion failed** means the file is not
the Miner Dig Deep package, or the memory card is full.

## Controls
| Vita | Action |
|---|---|
| Left stick / D-pad | Move, climb, aim the dig up or down |
| Square (hold) | Dig |
| Square (press) | Use: shop, sell cart, teleporter, statistics board |
| Cross | Jump (menus: select) |
| Circle | Use item: ladder / lift, grabhook, parachute (menus: back) |
| L / R | Change dig tool / take out or put away the item |
| Right stick left / right | Previous / next item |
| START | Pause menu |
| SELECT | Return to the surface |
| Triangle | Inventory (menus: more info) |
| SELECT + L + R | "Stuck: reset player" menu |

## Optional: the PC (Steam) version
If you also own the Steam version, you can play it as an extra. It is less finished than the Xbox 360 version.

1. Copy the Steam game folder (the one with `UnityPlayer.dll` and the `*_Data` folder, about 211 MB) to
   `ux0:data/MinerDigDeepVita/pcgame/`.
2. Press the Steam-logo button on the game's LiveArea page. The first start converts the files (about 2.5 minutes).
3. Afterwards it asks whether to delete the copy on the Vita: Cross keeps it, holding Triangle for 2 seconds deletes it.

With only the PC files installed, the Start button opens the PC version too.

## Known issues
- Tested on one retail Vita only. PS TV and other firmwares are untested.
- Surface area: short stretches at about 50 fps instead of 60.
- Saving and loading pause the game for up to half a second.
- Music: it can slow down or loop wrongly after going down into the mine (reported, not yet fixed).
- The see-through patch in the trees near the tent and shop is not the lantern: it is a port addition so you can see the miner and the building. In 00.04 and older it cannot be turned off.
- The PC version does not match the original in every detail.

## Saves
Saves are in `ux0:data/MinerDigDeepVita/`. Back that folder up if you care about your mine.

## Building from source
VitaSDK with vitaGL. The framework it builds on is included in `xna-vita-framework/`.

    sh dev_shared/build_vita.sh

## Licence
The port's own code is **GPL-3.0-or-later** (`LICENSE`). Third-party parts (vitaGL, vitaShaRK, FFmpeg XMA2 decoder, zlib,
libpng, libogg, libvorbis, SQLite, xna-vita-framework) keep their own licences, listed in `docs/THIRD_PARTY_LICENSES.md`
and shipped inside the VPK.

*Miner Dig Deep* belongs to its authors. This port's game logic was rewritten in C++ by studying the original game's
decompiled code, so that it plays the same; it is a derivative work made without the authors' permission, and it will be
taken down if they ask. The game's written text (item names and descriptions, help pages, ending and credits) is copied
into the code as it is in the original. No game files, textures or sound are distributed; the home screen images show the
game's character and the Steam logo, which belong to their owners. The GPL licence of this port does not cover any of the
original game's text or artwork.

Provided as is, without warranty; use at your own risk.

Made with heavy use of AI: most of the code was written by AI tools under human direction.
