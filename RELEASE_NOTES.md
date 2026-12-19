# Miner Dig Deep for PS Vita 00.04

Unofficial fan-made port. No game files included: copy your own Xbox 360 file
`246447906ABC96AE73DA27729287EDBC1531E4A958` (no renaming needed) to `ux0:data/MinerDigDeepVita/`, install the VPK,
start. `libshacccg.suprx` is required. Full steps: README.md.

The game logic was rewritten in C++ from the original game's decompiled code, and the game's written text is included in
it. This is a derivative work made without the authors' permission; it will be taken down if they ask.

## New since 00.03
- Inside a games collection, opening the Xbox Guide no longer also presses Start in the game. Nothing else changes for the standalone app.

## New in 00.03
- Help and options screens run at 60 fps (a help page dropped to 32).
- A save that was cut off by a crash or power loss is now restored at the next start.
- A damaged save loads its last good copy.
- Clear on-screen message when the game file is missing or wrong.
- Optional PC (Steam) version as an extra, converted on the Vita from your own copy, with its own LiveArea button.
- Less writing to the memory card while playing.

## Known issues
- Tested on one retail Vita (3.65) only.
- Short stretches at about 50 fps on the surface; saving and loading pause for up to half a second.
- Music can slow down or loop wrongly after going down into the mine.
- The see-through patch in the trees near the tent and shop (a port addition, not the lantern) cannot be turned off yet.
- The PC version does not match the original in every detail.
