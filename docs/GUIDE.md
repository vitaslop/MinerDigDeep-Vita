# Guide

## Game file

`Content/<profile>/584E07D2/00000002/` on an Xbox 360 drive, about 10 MB. Keep its name. The Vita needs about 30 MB free on `ux0:`.

| Message | Fix |
|---|---|
| Game file not found | Check the folder and file name |
| Conversion failed | Wrong file, or the memory card is full |

Don't delete the old bubble when updating.

## More controls

| Button | Action |
|---|---|
| L / R in the shop | Buy / sell |
| L + R + D-pad Down in the main menu | Cheats and extra settings (cheats stay in your save) |

## PC version

If you set it up with an earlier release, choose "PC version" in the main menu. It can't easily be added in 0.90.

| Button | Action, where it differs |
|---|---|
| Square | Also the sell cart and statistics board |
| L | Change digging tool |
| R | Take out or put away item |
| Right stick left / right | Previous or next item |
| START | Pause |
| SELECT | Return to the surface |
| L + R + SELECT + START, 2 seconds | Xbox 360 version |

## Known issues

- Music may slow down or loop wrongly after you go into the mine
- Short pauses when loading and in the save menu
- The PC version differs from the original in places
- Tested on one Vita (firmware 3.65) and one PS TV

## Saves

`ux0:data/MinerDigDeepVita/`

## Building

VitaSDK with vitaGL: `sh dev_shared/build_vita.sh`

## Licence

The port's own code is GPL-3.0-or-later. The game logic was rewritten in C++ from the original's decompiled code and includes the game's written text; the licence doesn't cover the original text or artwork. The LiveArea pictures show the game's character and the Steam logo, which belong to their owners. Provided as is, without warranty.
