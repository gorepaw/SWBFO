# Game simulation library. Pure C++: no Godot headers (see docs/ARCHITECTURE.md).
add_library(swbfo_core STATIC
  src/aim_assist.cpp
  src/bot.cpp
  src/body.cpp
  src/bot_roster.cpp
  src/build_info.cpp
  src/client.cpp
  src/combat.cpp
  src/city_battle.cpp
  src/city_ships.cpp
  src/conquest.cpp
  src/crafting.cpp
  src/flora.cpp
  src/galaxy.cpp
  src/groups.cpp
  src/heightfield.cpp
  src/hub.cpp
  src/hub_city_battle.cpp
  src/hub_edit.cpp
  src/hub_editor.cpp
  src/ini.cpp
  src/items.cpp
  src/json.cpp
  src/loadout.cpp
  src/loot.cpp
  src/melee_combo.cpp
  src/movement.cpp
  src/nav.cpp
  src/auth.cpp
  src/awards.cpp
  src/net/link.cpp
  src/net/pack.cpp
  src/net/protocol.cpp
  src/net/udp.cpp
  src/persistence.cpp
  src/profession.cpp
  src/xp_help.cpp
  src/planet_control.cpp
  src/pvp.cpp
  src/quest.cpp
  src/quest_looks.cpp
  src/terminal_services.cpp
  src/arcade.cpp
  src/roulette.cpp
  src/sabacc.cpp
  src/server.cpp
  src/chat.cpp
  src/name_rules.cpp
  src/socials.cpp
  src/server_crafting.cpp
  src/server_professions.cpp
  src/server_services.cpp
  src/server_arcade.cpp
  src/server_awards.cpp
  src/server_structures.cpp
  src/server_decor.cpp
  src/server_vendors.cpp
  src/resource_spawns.cpp
  src/server_resources.cpp
  src/server_installations.cpp
  src/server_npc_specials.cpp
  src/server_factories.cpp
  src/server_cities.cpp
  src/server_settlements.cpp
  src/server_city_quests.cpp
  src/server_tow.cpp
  src/server_unstuck.cpp
  src/server_quests.cpp
  src/server_sabacc.cpp
  src/server_gates.cpp
  src/server_hub_edit.cpp
  src/server_groups.cpp
  src/server_social.cpp
  src/server_ships.cpp
  src/server_city_battle.cpp
  src/server_planet_control.cpp
  src/server_specialists.cpp
  src/server_gadgets.cpp
  src/server_targeting.cpp
  src/server_perks.cpp
  src/server_vehicles.cpp
  src/ships.cpp
  src/slots.cpp
  src/npc_special.cpp
  src/specialist.cpp
  src/species.cpp
  src/starports.cpp
  src/structures.cpp
  src/cities.cpp
  src/city_quests.cpp
  src/telemetry.cpp
  src/vehicle.cpp
  src/wildlife.cpp
  src/encounter.cpp
  src/world.cpp)
target_include_directories(swbfo_core PUBLIC include)
# The bot roster, built in (core/embed_roster.cmake): game/items/bot_roster.ini
# as bytes, rewritten whenever the file changes.
set(SWBFO_BOT_ROSTER ${PROJECT_SOURCE_DIR}/game/items/bot_roster.ini)
set(SWBFO_BOT_ROSTER_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/bot_roster_data.cpp)
add_custom_command(
  OUTPUT ${SWBFO_BOT_ROSTER_CPP}
  COMMAND ${CMAKE_COMMAND} -DINPUT=${SWBFO_BOT_ROSTER} -DOUTPUT=${SWBFO_BOT_ROSTER_CPP}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_roster.cmake
  DEPENDS ${SWBFO_BOT_ROSTER} ${CMAKE_CURRENT_SOURCE_DIR}/embed_roster.cmake
  COMMENT "Building in the bot roster"
  VERBATIM)
target_sources(swbfo_core PRIVATE ${SWBFO_BOT_ROSTER_CPP})
# Packed snapshots (net/pack.h) deflate against the last acknowledged one.
target_link_libraries(swbfo_core PRIVATE swbfo::zlib)
# Join tokens (auth.h) are Ed25519-signed.
target_link_libraries(swbfo_core PRIVATE swbfo::monocypher)
# On build_info.cpp alone (and kept out of the PCH): a definition on the whole
# target would differ from the targets that reuse its PCH.
set_source_files_properties(src/build_info.cpp PROPERTIES
  COMPILE_DEFINITIONS SWBFO_VERSION="${PROJECT_VERSION}"
  SKIP_PRECOMPILE_HEADERS ON)
if(SWBFO_PCH)
  target_precompile_headers(swbfo_core PRIVATE
    <algorithm> <array> <chrono> <cmath> <cstdint> <cstdio> <filesystem> <format>
    <fstream> <functional> <limits> <map> <memory> <mutex> <numbers> <optional>
    <set> <span> <sstream> <stdexcept> <string> <string_view> <tuple>
    <unordered_map> <utility> <vector>)
endif()
if(WIN32)
  target_link_libraries(swbfo_core PUBLIC ws2_32)
endif()
swbfo_target_warnings(swbfo_core)

# SQLite implementation of the persistence interfaces, kept out of swbfo_core.
add_library(swbfo_sqlite_store STATIC src/sqlite_store.cpp)
target_link_libraries(swbfo_sqlite_store PUBLIC swbfo_core PRIVATE swbfo::sqlite3)
swbfo_target_warnings(swbfo_sqlite_store)
swbfo_reuse_pch(swbfo_sqlite_store)

foreach(test core_test movement_test nav_test net_test persistence_test combat_test match_test hub_test species_test items_test wildlife_test loot_test quest_test vehicle_test space_test ship_hits_test profession_test crafting_test services_test modes_test specialist_test galaxy_test auth_test chat_test slots_test arcade_test roulette_test sabacc_test bug_report_test awards_test structures_test decor_test resource_spawn_test installation_test ships_test architect_test factory_test city_test city_quest_test vendor_test npc_special_test gm_test group_test city_battle_test city_battle_bots_test city_battle_ships_test city_battle_town_test melee_combo_test name_rules_test roster_test planet_control_test sources_test hub_edit_test signature_test)
  add_executable(${test} tests/${test}.cpp)
  target_link_libraries(${test} PRIVATE swbfo_core swbfo_sqlite_store)
  swbfo_target_warnings(${test})
  swbfo_reuse_pch(${test})
  add_test(NAME ${test} COMMAND ${test})
endforeach()
# Friends and ignores (docs/SOCIAL.md).
add_executable(social_test tests/social_test.cpp)
target_link_libraries(social_test PRIVATE swbfo_core swbfo_sqlite_store)
swbfo_target_warnings(social_test)
swbfo_reuse_pch(social_test)
add_test(NAME social_test COMMAND social_test)
# Signs join tokens itself, as the accounts API does.
target_link_libraries(auth_test PRIVATE swbfo::monocypher)
# Also opens a database directly, to fake one from a newer build.
target_link_libraries(persistence_test PRIVATE swbfo::sqlite3)
