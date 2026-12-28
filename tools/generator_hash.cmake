# Writes MP7_GENERATOR_HASH: one SHA-1 over everything that decides what players' setup
# compiles, and MP7_MODULE_TEMPLATE_HASH: one over the part only the main module contains.
# Runs at every build of mp7-prepare, so it sees a change of a file's content even when its
# modification time stays the same.
# Line endings don't count: Windows checkouts have CRLF, and netplay between a Windows and a
# Linux or macOS release needs the same hash on both.
# cmake -DDOLPHIN_DIR=... -DOUTPUT=... -P generator_hash.cmake
file(GLOB_RECURSE FILES RELATIVE "${DOLPHIN_DIR}"
  "${DOLPHIN_DIR}/DolRecomp/src/*.[ch]"
  "${DOLPHIN_DIR}/GXRuntime/include/*.h"
  "${DOLPHIN_DIR}/GXRuntime/src/core/*.[ch]"
  "${DOLPHIN_DIR}/Source/Core/Core/PowerPC/StaticRecomp/*ABI.h")
if(NOT FILES)
  message(FATAL_ERROR "No recompiler sources in ${DOLPHIN_DIR}")
endif()
# The overlays don't contain the module template, so a change there must not recompile their
# 129 packs. This is its hash in 0.3.10, kept so that packs from that version stay valid.
# Remove the entry when something else changes the generator hash anyway.
set(TEMPLATE_0310 "module-template/module_export.c")
list(APPEND FILES "${TEMPLATE_0310}")
list(SORT FILES)
set(LIST "")
foreach(FILE IN LISTS FILES)
  if(FILE STREQUAL TEMPLATE_0310)
    string(APPEND LIST "94152612ca7d2dfe812dea860f4723d66c8daff5 ${FILE}\n")
    continue()
  endif()
  file(READ "${DOLPHIN_DIR}/${FILE}" SOURCE)
  string(REPLACE "\r" "" SOURCE "${SOURCE}")
  string(SHA1 HASH "${SOURCE}")
  string(APPEND LIST "${HASH} ${FILE}\n")
endforeach()
string(SHA1 HASH "${LIST}")

file(GLOB TEMPLATE_FILES RELATIVE "${DOLPHIN_DIR}"
  "${DOLPHIN_DIR}/module-template/*.[ch]")
list(SORT TEMPLATE_FILES)
set(LIST "")
foreach(FILE IN LISTS TEMPLATE_FILES)
  file(READ "${DOLPHIN_DIR}/${FILE}" SOURCE)
  string(REPLACE "\r" "" SOURCE "${SOURCE}")
  string(SHA1 FILE_HASH "${SOURCE}")
  string(APPEND LIST "${FILE_HASH} ${FILE}\n")
endforeach()
string(SHA1 TEMPLATE_HASH "${LIST}")

set(TEXT "#define MP7_GENERATOR_HASH \"${HASH}\"\n#define MP7_MODULE_TEMPLATE_HASH \"${TEMPLATE_HASH}\"\n")
set(OLD "")
if(EXISTS "${OUTPUT}")
  file(READ "${OUTPUT}" OLD)
endif()
if(NOT OLD STREQUAL TEXT)
  file(WRITE "${OUTPUT}" "${TEXT}")
endif()
