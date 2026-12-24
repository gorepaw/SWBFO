# What the website's galaxy and character pages show (docs/BACKEND.md, Public galaxy data): the
# live status file the server writes, and the read-only export of the character database.
add_library(swbfo_public STATIC public_status.cpp public_export.cpp)
target_include_directories(swbfo_public PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(swbfo_public PUBLIC swbfo_core PRIVATE swbfo::sqlite3)
swbfo_target_warnings(swbfo_public)
swbfo_reuse_pch(swbfo_public)

# Standalone game server: core/ in its own process, without Godot.
add_executable(swbfo_server main.cpp)
target_link_libraries(swbfo_server PRIVATE swbfo_core swbfo_sqlite_store swbfo_public)
if(WIN32)
  target_link_libraries(swbfo_server PRIVATE winmm)
endif()
swbfo_target_warnings(swbfo_server)
swbfo_reuse_pch(swbfo_server)

# Joins a server as a player for a few seconds and reports what it saw.
add_executable(swbfo_probe probe.cpp)
target_link_libraries(swbfo_probe PRIVATE swbfo_core)
swbfo_target_warnings(swbfo_probe)
swbfo_reuse_pch(swbfo_probe)

# Checks every hub's people and terminals can be walked to (game/imported_assets).
add_executable(swbfo_hub_audit hub_audit.cpp)
target_link_libraries(swbfo_hub_audit PRIVATE swbfo_core)
swbfo_target_warnings(swbfo_hub_audit)
swbfo_reuse_pch(swbfo_hub_audit)

# Faction balance: whole bot battles on a simulated clock, into a database of their own.
add_executable(swbfo_balance balance.cpp balance_hunt.cpp)
target_link_libraries(swbfo_balance PRIVATE swbfo_core swbfo::sqlite3)
swbfo_target_warnings(swbfo_balance)
swbfo_reuse_pch(swbfo_balance)

# Every weapon's stats as the game works them out, as JSON for the website's wiki.
add_executable(swbfo_wiki_export wiki_export.cpp)
target_link_libraries(swbfo_wiki_export PRIVATE swbfo_core)
swbfo_target_warnings(swbfo_wiki_export)
swbfo_reuse_pch(swbfo_wiki_export)

# The bot roster checked and its bots printed, for the Roster Editor (tools/roster).
add_executable(swbfo_roster roster_tool.cpp)
target_link_libraries(swbfo_roster PRIVATE swbfo_core nlohmann_json::nlohmann_json)
swbfo_target_warnings(swbfo_roster)
swbfo_reuse_pch(swbfo_roster)

# The public galaxy data as JSON, from the character database opened read-only.
add_executable(swbfo_public_export public_export_main.cpp)
target_link_libraries(swbfo_public_export PRIVATE swbfo_public)
swbfo_target_warnings(swbfo_public_export)
swbfo_reuse_pch(swbfo_public_export)

# Its tests: the status file and the export (own target: tests run from the repo root).
add_executable(public_test public_test.cpp)
target_include_directories(public_test PRIVATE ${CMAKE_SOURCE_DIR}/core/tests)
target_link_libraries(public_test PRIVATE swbfo_public swbfo_sqlite_store swbfo::sqlite3)
swbfo_target_warnings(public_test)
swbfo_reuse_pch(public_test)
add_test(NAME public_test COMMAND public_test)
