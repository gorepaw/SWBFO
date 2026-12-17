# Standalone game server: core/ in its own process, without Godot.
add_executable(swbfo_server main.cpp)
target_link_libraries(swbfo_server PRIVATE swbfo_core swbfo_sqlite_store)
if(WIN32)
  target_link_libraries(swbfo_server PRIVATE winmm)
endif()
swbfo_target_warnings(swbfo_server)

# Joins a server as a player for a few seconds and reports what it saw.
add_executable(swbfo_probe probe.cpp)
target_link_libraries(swbfo_probe PRIVATE swbfo_core)
swbfo_target_warnings(swbfo_probe)

# Checks every hub's people and terminals can be walked to (game/imported_assets).
add_executable(swbfo_hub_audit hub_audit.cpp)
target_link_libraries(swbfo_hub_audit PRIVATE swbfo_core)
swbfo_target_warnings(swbfo_hub_audit)

# Faction balance: whole bot battles on a simulated clock, into a database of their own.
add_executable(swbfo_balance balance.cpp)
target_link_libraries(swbfo_balance PRIVATE swbfo_core swbfo::sqlite3)
swbfo_target_warnings(swbfo_balance)

# Every weapon's stats as the game works them out, as JSON for the website's wiki.
add_executable(swbfo_wiki_export wiki_export.cpp)
target_link_libraries(swbfo_wiki_export PRIVATE swbfo_core)
swbfo_target_warnings(swbfo_wiki_export)
