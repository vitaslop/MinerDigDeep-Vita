# Licences of the Vita app

## This port's own code: GPL-3.0-or-later
The code written for this port (`vita/src`, `dev_shared`, CMake files, own shaders) is licensed under the GNU General Public
License, version 3 or (at your option) any later version. Full text: `LICENSE` in the repository root and
`licenses/GPL-3.0.txt` in the VPK. vitaGL (LGPL-3.0-or-later) is linked statically. The game, its art, sounds and music
belong to their owners and are not covered by this licence.

## Third-party code

| Component | Where | Licence | Notice in the VPK |
|---|---|---|---|
| FFmpeg 8.0.1, XMA2 (WMA Pro) decoder subset | `vita/third_party/xma` | LGPL-2.1-or-later | `licenses/FFmpeg/` |
| SQLite amalgamation | `vita/third_party/sqlite` | public domain | `licenses/NOTICE.txt` |
| vitaGL (static, from VitaSDK) | link library | LGPL-3.0-or-later | `licenses/vitaShaRK-LGPL-3.0.txt` (same text), `licenses/GPL-3.0.txt` |
| pthread-embedded (static, from VitaSDK) | link library | LGPL-2.1-or-later | `licenses/FFmpeg/COPYING.LGPLv2.1` (same text) |
| vitaShaRK (static, from VitaSDK) | link library | LGPL-3.0 | `licenses/vitaShaRK-LGPL-3.0.txt` |
| xna-vita-framework | `xna-vita-framework/` | MIT, Copyright (c) 2026 VitaSlop | `licenses/xna-vita-framework-MIT.txt` |
| minimp3 | `xna-vita-framework/third_party/minimp3` | CC0 | `licenses/NOTICE.txt` |
| stb_vorbis | `xna-vita-framework/third_party/stb_vorbis` | MIT or public domain | `licenses/NOTICE.txt` |
| LZX decoder after libmspack `lzxd.c`, (C) Stuart Caie (PC tool, not in the app) | `vita/tools/convert360/lzx.py` | LGPL-2.1 | `licenses/LGPL-2.1-libmspack.txt` |
| Package reader after Velocity `StfsPackage` | `xna-vita-framework/modules/x360conv/src/x360/conv/stfs.cpp` | GPL-3.0 | `licenses/GPL-3.0.txt` |
| `System.Random` from the .NET reference source | `vita/src/x360/random360.cpp` | MIT, (c) Microsoft | `licenses/dotnet-MIT.txt` |
| DejaVu fonts (glyph images) | `xna-vita-framework/core/src/achievements_font.inc` | Bitstream Vera licence | `licenses/DejaVu-fonts.txt` |
| Inter font (glyph images) | `vita/src/xgc/guide/guide_font.h` | SIL OFL 1.1 | `licenses/Inter-OFL-1.1.txt` |
| libvorbis, libogg | link libraries (VitaSDK) | BSD-3-Clause | `licenses/libogg-libvorbis.txt` |
| libpng | link library (VitaSDK) | PNG Reference Library License | `licenses/libpng.txt` |
| zlib | link library (VitaSDK) | zlib | `licenses/zlib.txt` |
| SceShaccCgExt 1.0.1 (static, from VitaSDK), https://github.com/bythos14/SceShaccCgExt/tree/v1.0.1 | link library | GPL-3.0 | `licenses/GPL-3.0.txt` |
| newlib (C library, from VitaSDK) | link library | BSD-style licences | `licenses/newlib.txt` |
| mathneon, taiHEN stubs | link libraries (VitaSDK) | their own permissive licences | `licenses/NOTICE.txt` |

## FFmpeg (LGPL-2.1+)
This software uses code of FFmpeg (https://ffmpeg.org) licensed under the LGPLv2.1; its source (the files in
`vita/third_party/xma`, from FFmpeg 8.0.1) is in this repository and the source archive. It decodes the sounds of the
player's own Xbox 360 package on the Vita. Only LGPL files are included; the file list is in `vita/third_party/xma/README.md`.

To rebuild with a modified copy: replace the files under `vita/third_party/xma/ffmpeg` and run `sh dev_shared/build_vita.sh`,
which relinks the app.
