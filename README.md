# Miner Dig Deep for PS Vita

An unofficial fan port of the Xbox 360 indie game *Miner Dig Deep*. **No game files are included**: you need your own copy.
Not affiliated with or endorsed by the game's developers.

Made with heavy use of AI: most of the code was written by AI tools under human direction.

Download: see Releases. What changed in each version is in the release notes.

## What you need
- A PS Vita or PS TV with HENkaku or Ensō (tested on firmware 3.65).
- Your Xbox 360 game file, `246447906ABC96AE73DA27729287EDBC1531E4A958` (about 10 MB). On an Xbox 360 drive it is in
  `Content/<profile>/584E07D2/00000002/`.
- `libshacccg.suprx` in `ur0:data/`. The [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases) app installs it.
- About 30 MB free on `ux0:`.

## Install
1. Copy the game file to `ux0:data/MinerDigDeepVita/` (create the folder, don't rename the file).
2. Install the VPK with VitaShell and start the game. The first start takes about a minute to convert your game file. Don't
   power off while it does.

**Updating:** install the new version over the old one and don't delete the old bubble. Your saves and settings stay.

**"Game file not found"** means the folder or file name is wrong. **"Conversion failed"** means it is a different file or the
memory card is full.

## Features
- The full Xbox 360 game at the Vita's own resolution, close to 60 fps.
- Saves that survive a power loss.
- Options for music, sound, rumble, camera shake and see-through trees.

## Controls

| Vita | Xbox 360 version |
|---|---|
| Left stick / D-pad | Move, climb, aim up or down |
| Right stick up / down | Move the lift you are standing on |
| Square | Dig, enter the shop, save at the tent, use a teleporter |
| Cross | Jump, select |
| Circle | Use your item, go back |
| Triangle | Inventory |
| R | Put the item away |
| L / R in the shop | Switch between buying and selling |
| START or SELECT | Main menu |
| L + R + SELECT underground | Get unstuck |
| L + R + D-pad Down on the main menu | Cheats and extra settings (cheats stay in your save once you save) |

The PC version is the same except:

| Vita | PC version |
|---|---|
| Square | Also the sell cart and statistics board |
| L | Change the digging tool |
| R | Take out or put away the item |
| Right stick left / right | Previous or next item |
| START | Pause menu |
| SELECT | Return to the surface |
| L + R + SELECT + START for 2 seconds | Go to the Xbox 360 version |

## The PC (Steam) version
If you set up the PC version with an earlier release, it still works: choose "PC version" in the main menu. There is
no easy way to add it in this release; that is planned for the next one.

## Known issues
- Only tested on one Vita and one PS TV.
- The music may slow down or loop wrongly after you go down into the mine.
- Loading and the save menu cause short hitches.
- The PC version doesn't match the original in every detail.

## Saves
Everything is in `ux0:data/MinerDigDeepVita/`. Copy that folder if you want a backup.

## Building
You need VitaSDK with vitaGL. The rest is included: `sh dev_shared/build_vita.sh`

## Licence
Copyright (c) 2026 VitaSlop. The port's own code is GPL-3.0-or-later (`LICENSE`). Third-party parts keep their own licences, listed in
`docs/THIRD_PARTY_LICENSES.md` and included in the VPK.

*Miner Dig Deep* belongs to its authors. The port's game logic was rewritten in C++ from the original game's decompiled code,
and it contains the game's written text. It was made without the authors' permission and will be taken down if they ask. No
game files, textures or sound are included. The LiveArea pictures show the game's character and the Steam logo, which belong to
their owners. The port's licence doesn't cover the original game's text or artwork.

Provided as is, without warranty.
