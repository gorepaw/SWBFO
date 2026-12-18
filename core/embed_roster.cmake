# Writes the bot roster (game/items/bot_roster.ini) into a C++ source as bytes,
# so the game and server carry the roster they were built with
# (core/src/bot_roster.cpp: stock_roster_text). Run by core/CMakeLists.txt's
# custom command whenever the file changes:
#   cmake -DINPUT=<bot_roster.ini> -DOUTPUT=<bot_roster_data.cpp> -P embed_roster.cmake
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" hex_length)
math(EXPR size "${hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
# (Lines of 16 bytes.)
string(REGEX REPLACE "(0x[0-9a-f][0-9a-f],(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],))" "\\1\n" bytes "${bytes}")
set(text "// Written by core/embed_roster.cmake from game/items/bot_roster.ini: don't edit.\n#include <cstddef>\n\nnamespace swbfo::core {\nextern const unsigned char bot_roster_ini[];\nextern const size_t bot_roster_ini_size;\nconst unsigned char bot_roster_ini[] = {\n${bytes}0x00};\nconst size_t bot_roster_ini_size = ${size};\n} // namespace swbfo::core\n")
# Only when it changed: an unchanged file doesn't rebuild what includes it.
if(EXISTS "${OUTPUT}")
  file(READ "${OUTPUT}" old)
  if(old STREQUAL text)
    return()
  endif()
endif()
file(WRITE "${OUTPUT}" "${text}")
