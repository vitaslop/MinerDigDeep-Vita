# FW: cmake. include(${XNA_FW_DIR}/cmake/xna_fw_record.cmake) in a project's top CMakeLists: writes <project>/fw_commit.txt with the
# framework commit this configure used, so tools/fw_consumers.py can tell current / pinned / silently stale. Also sets XNA_FW_COMMIT.
execute_process(COMMAND git -C "${XNA_FW_DIR}" rev-parse --short HEAD OUTPUT_VARIABLE XNA_FW_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(XNA_FW_COMMIT)
  file(WRITE "${CMAKE_SOURCE_DIR}/fw_commit.txt" "${XNA_FW_COMMIT}\n")
endif()
