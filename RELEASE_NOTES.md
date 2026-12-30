# Miner Dig Deep for PS Vita 0.90

An unofficial fan port of the Xbox 360 indie game *Miner Dig Deep*. You need your own copy of the game.

Made with heavy use of AI: most of the code was written by AI tools under human direction.

## What you need
- Your Xbox 360 game file, `246447906ABC96AE73DA27729287EDBC1531E4A958`. Put it in `ux0:data/MinerDigDeepVita/`.
- `libshacccg.suprx` in `ur0:data/`. The [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases) app installs it for you.

## Install
Install `MinerDigDeepVita-00.90.vpk` with VitaShell and start the game. The first start takes about a minute to convert your game file.

**Updating from 00.04:** install the new version over the old one. Don't delete the old bubble first. Your saves and settings stay, and you don't need the game file again.

## Controls
- Left stick or D-pad: move, climb, aim up or down
- Square: dig, enter the shop, save at the tent, use a teleporter
- Cross: jump
- Circle: use your item
- R: put the item away
- Triangle: inventory
- START: main menu
- L + R + SELECT underground: get unstuck

## What's new
- The game runs much more smoothly, close to 60 fps (99% of frames within 17.14 ms, slowest 29.01 ms, measured on a PS TV with a slightly older build).
- Saving and changing options no longer freeze the game for a moment.
- If the Vita loses power while saving, the game goes back to your last good save.
- You can turn off the see-through trees near the tent and shop, and adjust rumble and camera shake.
- Trees no longer lose their leaves after loading a save.
- The "stuck" screen no longer closes by itself.
- New LiveArea page. The Steam button is gone because it didn't work. If you already set up the PC version, it is still in the main menu as "PC version".

## Known issues
- Only tested on one Vita and one PS TV.
- The music may slow down or loop wrongly after you go down into the mine.

Source code: `MinerDigDeepVita-source.zip`, licensed GPL-3.0-or-later. Made without the original authors' permission; more in the README.
