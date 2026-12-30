cmake_minimum_required(VERSION 3.5)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "VITASDK is not set")
  endif()
endif()
project(MinerDigDeepVita C CXX)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_TITLEID "MINE00001")
set(VITA_APP_NAME "Miner Dig Deep")
set(VITA_VERSION "00.90")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -Wall -mfpu=neon")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O2 -Wall -mfpu=neon -fno-exceptions -fno-rtti")
# FW: keep build paths (user/drive names) out of __FILE__/assert strings and debug info
set(PREFIX_MAP "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=vita -ffile-prefix-map=${CMAKE_BINARY_DIR}=build")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${PREFIX_MAP}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${PREFIX_MAP}")

file(GLOB RENDER_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/render/*.cpp)
file(GLOB AUDIO_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/audio/*.cpp)
# Game core. physics_*.cpp (card C3) is picked up automatically once it exists.
# ~/vitasdk has no sqlite3.h, so the SQLite amalgamation is vendored (third_party/sqlite) for the PC-compatible save DB.
set(SQLITE_DIR ${CMAKE_SOURCE_DIR}/third_party/sqlite)
set(SQLITE_SRC ${SQLITE_DIR}/sqlite3.c ${SQLITE_DIR}/vita_stubs.c)
set_source_files_properties(${SQLITE_DIR}/sqlite3.c PROPERTIES COMPILE_FLAGS
  "-I${SQLITE_DIR}/shim -w -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_THREADSAFE=0 -DSQLITE_TEMP_STORE=3 -DSQLITE_OMIT_WAL -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DEFAULT_LOCKING_MODE=1 -DSQLITE_OMIT_DEPRECATED")
file(GLOB GAME_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/game/*.cpp)
# Bit-exact float parity with the C# (host tests): no FMA contraction, and never -ffast-math for the game core.
set_source_files_properties(${GAME_SRC} PROPERTIES COMPILE_FLAGS "-ffp-contract=off -fno-fast-math")
# Menu UI (card F1a); main.cpp wiring is separate (ui.h).
file(GLOB UI_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/ui/*.cpp)
# XNA shim: the xna-vita-framework core/ (headers <xna/...>, null backend). Its sources are compiled here directly (the
# framework's own CMake also builds its host tests/sample, which a game build does not need). The framework's mixer and
# Vita platform are NOT used: MDD keeps its own audio/render code and its Vita backend (src/x360/vita_backend).
# Lookup: -DXNA_FW_DIR / env XNA_FW_DIR, then <repo>/xna-vita-framework (vendored in the public repo and the source zip), then
# the sibling checkout <repo>/../xna-vita-framework (dev layout).
if(NOT XNA_FW_DIR AND DEFINED ENV{XNA_FW_DIR})
  set(XNA_FW_DIR "$ENV{XNA_FW_DIR}")
endif()
if(NOT XNA_FW_DIR)
  foreach(_c "${CMAKE_SOURCE_DIR}/../xna-vita-framework" "${CMAKE_SOURCE_DIR}/../../xna-vita-framework")
    if(EXISTS "${_c}/core/include/xna/backend.h")
      get_filename_component(XNA_FW_DIR "${_c}" ABSOLUTE)
      break()
    endif()
  endforeach()
endif()
set(XNA_FW_DIR "${XNA_FW_DIR}" CACHE PATH "xna-vita-framework checkout")
if(NOT EXISTS "${XNA_FW_DIR}/core/include/xna/backend.h")
  message(FATAL_ERROR "xna-vita-framework not found (tried XNA_FW_DIR, <repo>/xna-vita-framework, <repo>/../xna-vita-framework; pass -DXNA_FW_DIR=<path>)")
endif()
# FW: writes fw_commit.txt (which framework this build used; tools/fw_consumers.py)
include(${XNA_FW_DIR}/cmake/xna_fw_record.cmake)
file(GLOB XNA_CORE_SRC CONFIGURE_DEPENDS ${XNA_FW_DIR}/core/src/*.cpp)
add_library(xna_core STATIC ${XNA_CORE_SRC} ${XNA_FW_DIR}/core/backend/null/xna_null.cpp)
target_include_directories(xna_core PUBLIC ${XNA_FW_DIR}/core/include ${XNA_FW_DIR}/core/backend/null)
set_target_properties(xna_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
# Same flags as the game code (bit-exact floats; the old shim was built with them too).
target_compile_options(xna_core PRIVATE -ffp-contract=off -fno-fast-math)
# The framework headers use C++17 (inline vars etc.): game sources that include them need it too.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# The Xbox 360 game (cards K1-K8): vita/src/x360 (+ xna shim, menus). Includes are "x360/..." from src, via -iquote.
file(GLOB X360_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/x360/*.cpp ${CMAKE_SOURCE_DIR}/src/x360/vita_backend/*.cpp ${CMAKE_SOURCE_DIR}/src/x360/menus/*.cpp)
set_source_files_properties(${X360_SRC} PROPERTIES COMPILE_FLAGS "-ffp-contract=off -fno-fast-math -iquote ${CMAKE_SOURCE_DIR}/src")
# On-Vita converter of the player's 360 package (K13) + the .xma audio plugin. MDD_HAVE_XMA enables the decoder; its
# header (xma_api.h) is reached by -iquote only, so FFmpeg's own headers never shadow system ones.
file(GLOB X360_CONV_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/x360/conv/*.cpp)
# The 360 package is converted by the framework converter xvc (xvc_convert.cpp glue + library below); what is left in
# src/x360/conv is the glue, the .xma audio plugin and decoder wrapper, pyjson (shared with pc_conv) and vita_glyphs.
set_source_files_properties(${X360_CONV_SRC} PROPERTIES COMPILE_FLAGS
  "-ffp-contract=off -fno-fast-math -DMDD_HAVE_XMA -iquote ${CMAKE_SOURCE_DIR}/src -iquote ${CMAKE_SOURCE_DIR}/third_party/xma")
# L2j5: on-Vita converter of the player's PC (Unity) game into pack/ (same flags as the host test: no FMA contraction, so
# float output is byte-equal to the Python reference). Uses zlib (linked) and x360/conv/pyjson.cpp (above).
file(GLOB PC_CONV_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/pc_conv/*.cpp)
set_source_files_properties(${PC_CONV_SRC} PROPERTIES COMPILE_FLAGS "-ffp-contract=off -fno-fast-math -iquote ${CMAKE_SOURCE_DIR}/src")
# FFmpeg 8.0.1 xma2 decoder subset (LGPL-2.1+, vita/third_party/xma/README.md): plain C, own config.h, no configure.
file(GLOB_RECURSE XMA_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/third_party/xma/ffmpeg/*.c)
list(FILTER XMA_SRC EXCLUDE REGEX "tx_template[.]c$")   # #included by tx_float.c
add_library(xma STATIC ${XMA_SRC} ${CMAKE_SOURCE_DIR}/third_party/xma/xma_api.c)
target_compile_definitions(xma PRIVATE HAVE_AV_CONFIG_H)
target_compile_options(xma PRIVATE -std=gnu11 -O2 -Wno-deprecated-declarations)
target_include_directories(xma PRIVATE ${CMAKE_SOURCE_DIR}/third_party/xma ${CMAKE_SOURCE_DIR}/third_party/xma/ffmpeg)
# FW: framework converter xvc (modules/xvc) for the 360 first boot, same source list as the framework's xvc_port.cmake without
# libav: sounds stay .xma (xma_passthrough, decoded by third_party/xma), so sfx.c is replaced by a link stub.
set(_xc "${XNA_FW_DIR}/tools/xna_convert")
set(_xvc "${XNA_FW_DIR}/modules/xvc")
set(_x360 "${XNA_FW_DIR}/modules/x360conv/src")
file(GLOB XVC_C_SRC CONFIGURE_DEPENDS ${_xc}/*.c ${_xvc}/src/*.c)
list(FILTER XVC_C_SRC EXCLUDE REGEX "(effect_dump|xvc_kind_song_ogg|sfx|wma|xwb|xwv_dec|xact_export|xsb|convert_main|xvc_kind_song|xvc_kind_xact|xvc_kinds_xc)[.]c$")
add_library(xvc_conv STATIC ${XVC_C_SRC} ${_xvc}/src/xvc_source.cpp ${_x360}/x360/conv/stfs.cpp
  ${CMAKE_SOURCE_DIR}/src/x360/conv/xvc_sfx_stub.c)
target_compile_definitions(xvc_conv PRIVATE XNA_CONVERT_NO_MAIN)
# xvc_layout.c (xact_wire) needs xgs.c; keep its names apart from any XACT runtime of the engine (as xvc_port.cmake does)
foreach(_s xgs_close xgs_dump_json xgs_find_category xgs_find_rpc xgs_open xgs_open_mem)
  target_compile_definitions(xvc_conv PRIVATE ${_s}=xvcc_${_s})
endforeach()
target_include_directories(xvc_conv PUBLIC ${_xvc}/include PRIVATE ${_xvc}/src ${_xc} ${_x360} PRIVATE ${CMAKE_SOURCE_DIR}/src/x360/conv)
target_compile_options(xvc_conv PRIVATE -O2 -ffp-contract=off
  $<$<COMPILE_LANGUAGE:C>:-std=gnu11> $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17;-fno-exceptions;-fno-rtti>)
set_source_files_properties(${X360_CONV_SRC} PROPERTIES INCLUDE_DIRECTORIES "${_xvc}/include")
add_executable(${PROJECT_NAME} src/main.cpp src/input.cpp ${RENDER_SRC} ${AUDIO_SRC} ${GAME_SRC} ${UI_SRC} ${SQLITE_SRC} ${X360_SRC}
  ${X360_CONV_SRC} ${PC_CONV_SRC}
  ${XNA_FW_DIR}/modules/collection/xcollection.cpp  # FW: am I inside the collection, back to its menu
  src/xgc/mdd_guide.cpp src/xgc/guide/guide.c)  # FW: collection Guide
target_include_directories(${PROJECT_NAME} PRIVATE ${SQLITE_DIR} ${XNA_FW_DIR}/modules/tmf-transpiler/engine/vita ${XNA_FW_DIR}/modules/collection)
target_compile_definitions(${PROJECT_NAME} PRIVATE MDD_HAVE_PNG=1 MDD_HAVE_SQLITE=1)
target_link_libraries(${PROJECT_NAME}
  xna_core vitaGL vitashark SceShaccCgExt taihen_stub mathneon
  SceGxm_stub SceDisplay_stub SceCtrl_stub SceTouch_stub SceAppMgr_stub SceAppUtil_stub ScePower_stub SceCommonDialog_stub
  SceSysmodule_stub SceShaccCg_stub SceKernelDmacMgr_stub SceRtc_stub
  vorbisfile vorbis ogg SceAudio_stub xma xvc_conv png16 z m
  # FW: pthread linked whole: with some of its (weak) symbols missing, std::thread aborts at its first use (async save)
  -Wl,--whole-archive pthread -Wl,--no-whole-archive)

vita_create_self(eboot.bin ${PROJECT_NAME} UNSAFE)
vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
       ach/achievements.json achievements.json
       sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
       sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
       # L1j: second LiveArea button (frame1, Steam logo) launches the PC version with param=pc
       sce_sys/livearea/contents/frame1.png sce_sys/livearea/contents/frame1.png
       sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
       # 360 effects (K7), compiled by vitaGL at run time from app0:shaders360 (pack360/native/shaders overrides)
       src/x360/shaders/lantern.vert.cg shaders360/lantern.vert.cg
       src/x360/shaders/lantern.frag.cg shaders360/lantern.frag.cg
       src/x360/shaders/grass_sway.vert.cg shaders360/grass_sway.vert.cg
       src/x360/shaders/grass_sway.frag.cg shaders360/grass_sway.frag.cg
       src/x360/shaders/empty_parallax.vert.cg shaders360/empty_parallax.vert.cg
       src/x360/shaders/empty_parallax.frag.cg shaders360/empty_parallax.frag.cg
       # LGPL duties of the FFmpeg xma2 decoder (K13/K18): licence text + notice
       third_party/xma/COPYING.LGPLv2.1 licenses/FFmpeg/COPYING.LGPLv2.1
       third_party/xma/NOTICE.txt licenses/FFmpeg/NOTICE.txt
       # third-party notices (I2b)
       licenses/NOTICE.txt licenses/NOTICE.txt
       licenses/GPL-3.0.txt licenses/GPL-3.0.txt
       licenses/vitaShaRK-LGPL-3.0.txt licenses/vitaShaRK-LGPL-3.0.txt
       licenses/xna-vita-framework-MIT.txt licenses/xna-vita-framework-MIT.txt
       licenses/zlib.txt licenses/zlib.txt
       licenses/libpng.txt licenses/libpng.txt
       licenses/libogg-libvorbis.txt licenses/libogg-libvorbis.txt
       licenses/DejaVu-fonts.txt licenses/DejaVu-fonts.txt
       licenses/Inter-OFL-1.1.txt licenses/Inter-OFL-1.1.txt
       licenses/dotnet-MIT.txt licenses/dotnet-MIT.txt
       licenses/LGPL-2.1-libmspack.txt licenses/LGPL-2.1-libmspack.txt
       VERSION.txt VERSION.txt)
