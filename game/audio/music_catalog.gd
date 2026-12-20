# Every piece of music the game plays, Galaxies' and Battlefront II's, with a
# title, its length, a gain that brings it to one loudness with the rest, and
# tags that say where it belongs. The music player (music_player.gd) picks
# from them by where you are (pool()); its jukebox lists them by group.
#
# Galaxies' are MP3s swgtool extract-list takes out of its archives
# (game/audio/swg_audio_files.txt) to imported_assets/audio/swg; SWG below
# names them. Battlefront's are the WAVs bf2tool export-audio writes to
# imported_assets/audio/music, found through the cues in its sounds.json
# (<side>_<map>_amb_<start|middle|end|victory|defeat>, shell_soundtrack,
# metagame_menu_music); their files have only numbers for names, so each is
# called after its era and the battles that play it. A piece whose file is
# missing isn't listed.
#
#   var catalog := MusicCatalog.new()
#   catalog.build()
#   catalog.pool({"kind": "world", "planet": "tatooine", "hour": 6.0})  # [[track, weight], ...]
extends RefCounted

const SWG_DIR := "res://imported_assets/audio/swg"
const BF2_DIR := "res://imported_assets/audio"
const TARGET_LUFS := -16.5      # every piece brought toward this loudness
const MAX_GAIN_DB := 6.0        # by at most this much either way (a quiet piece stays quieter)
const STING_SECONDS := 15.0     # a Battlefront clip shorter: a victory or defeat sting, played only as one

const GW := "Galaxies: Planets & Wilds"
const BF2_GCW := "Battlefront II: Galactic Civil War"
const BF2_CW := "Battlefront II: Clone Wars"
const BF2_SPACE := "Battlefront II: Space"
const BF2_MENUS := "Battlefront II: Menus"
# The jukebox's own playlists, in its order: everything, then each group.
const ALL_SWG := "All of Galaxies"
const ALL_BF2 := "All of Battlefront II"
const EVERYTHING := "Everything"
const GROUPS := [EVERYTHING, ALL_SWG, ALL_BF2, GW, "Galaxies: Towns & Cantinas", "Galaxies: Film Themes",
		"Galaxies: Moods", "Galaxies: Combat", "Galaxies: Space", "Galaxies: Kashyyyk", "Galaxies: Quests & Fanfares",
		"Galaxies: Title & Intro", BF2_GCW, BF2_CW, BF2_SPACE, BF2_MENUS]

# Galaxies' pieces: file -> [title, group, seconds, loudness (LUFS), tags].
# Tags: a planet's name (its own), what land it suits (desert, grass, swamp,
# jungle, forest, gloom), explore (any wilds), theme (a film theme, now and
# then anywhere), <planet>_town and town (in town), cantina, dawn and dusk
# (by the planet's hour), combat, battle (a city battle), space, dungeon,
# title (the title screen). A piece with no tags is only the jukebox's.
# (Lengths and loudness measured from the 2005 release's files, ffprobe and
# ffmpeg's ebur128.)
const SWG := {
	"mus_theme_tatooine.mp3": ["Tatooine", "Galaxies: Planets & Wilds", 33.3, -16.1, ["tatooine"]],
	"mus_desert_amb_a.mp3": ["Desert Winds", "Galaxies: Planets & Wilds", 25.2, -28.6, ["desert"]],
	"mus_desert_amb_b.mp3": ["Dune Sea", "Galaxies: Planets & Wilds", 30.4, -28.6, ["desert"]],
	"mus_theme_naboo.mp3": ["Naboo", "Galaxies: Planets & Wilds", 55.3, -17.1, ["naboo"]],
	"grasslands_mus_lp.mp3": ["Grasslands", "Galaxies: Planets & Wilds", 24.5, -27.8, ["grass"]],
	"mus_explore_a.mp3": ["Exploration", "Galaxies: Planets & Wilds", 60.8, -20.2, ["explore"]],
	"mus_theme_corellia.mp3": ["Corellia", "Galaxies: Planets & Wilds", 28.1, -17.1, ["corellia"]],
	"mus_theme_generic_a.mp3": ["Frontier I", "Galaxies: Planets & Wilds", 39.7, -15.8, ["explore"]],
	"mus_theme_generic_b.mp3": ["Frontier II", "Galaxies: Planets & Wilds", 22.5, -15.3, ["explore"]],
	"mus_theme_generic_c.mp3": ["Frontier III", "Galaxies: Planets & Wilds", 26.1, -17.1, ["explore"]],
	"mus_swamp_amb_a.mp3": ["Swamp Mists", "Galaxies: Planets & Wilds", 23.0, -21.8, ["swamp"]],
	"mus_swamp_amb_b.mp3": ["Bog", "Galaxies: Planets & Wilds", 38.9, -24.0, ["swamp"]],
	"swamp_mus_lp.mp3": ["Swamplands", "Galaxies: Planets & Wilds", 34.2, -31.2, ["swamp"]],
	"mus_jungle_amb_a.mp3": ["Jungle Canopy", "Galaxies: Planets & Wilds", 43.0, -23.6, ["jungle"]],
	"mus_jungle_amb_b.mp3": ["Jungle Floor", "Galaxies: Planets & Wilds", 29.3, -17.7, ["jungle"]],
	"mus_theme_endor.mp3": ["Endor", "Galaxies: Planets & Wilds", 39.3, -19.9, ["endor"]],
	"mus_theme_dathomir.mp3": ["Dathomir", "Galaxies: Planets & Wilds", 25.7, -15.8, ["dathomir"]],
	"mus_gloom_a.mp3": ["Gloom I", "Galaxies: Planets & Wilds", 74.8, -17.7, ["gloom", "dungeon"]],
	"mus_gloom_b.mp3": ["Gloom II", "Galaxies: Planets & Wilds", 47.5, -17.3, ["gloom", "dungeon"]],
	"mus_sunrise_a.mp3": ["Sunrise I", "Galaxies: Planets & Wilds", 59.7, -23.2, ["dawn"]],
	"mus_sunrise_b.mp3": ["Sunrise II", "Galaxies: Planets & Wilds", 48.0, -23.4, ["dawn"]],
	"mus_sunset_a.mp3": ["Sunset I", "Galaxies: Planets & Wilds", 21.4, -14.4, ["dusk"]],
	"mus_sunset_b.mp3": ["Sunset II", "Galaxies: Planets & Wilds", 19.2, -17.8, ["dusk"]],
	"mus_underground_amb_a.mp3": ["Underground I", "Galaxies: Planets & Wilds", 46.5, -19.8, ["dungeon"]],
	"mus_underground_amb_b.mp3": ["Underground II", "Galaxies: Planets & Wilds", 32.8, -19.6, ["dungeon"]],
	"mus_underwater_amb_a.mp3": ["Underwater I", "Galaxies: Planets & Wilds", 42.1, -22.7, []],
	"mus_underwater_amb_b.mp3": ["Underwater II", "Galaxies: Planets & Wilds", 53.2, -21.0, []],
	"mus_starport_a_lp.mp3": ["Starport I", "Galaxies: Towns & Cantinas", 124.8, -13.3, ["town"]],
	"mus_starport_b.mp3": ["Starport II", "Galaxies: Towns & Cantinas", 63.0, -13.6, ["town"]],
	"mus_theed_palace_lp.mp3": ["Theed Palace", "Galaxies: Towns & Cantinas", 50.4, -19.6, ["naboo_town"]],
	"mus_thmpk_otoh_gunga_lp.mp3": ["Otoh Gunga", "Galaxies: Towns & Cantinas", 103.5, -19.7, ["naboo"]],
	"mus_id_tent_tatooine.mp3": ["Tatooine Settlement", "Galaxies: Towns & Cantinas", 52.4, -20.5, ["tatooine_town"]],
	"mus_id_tent_naboo.mp3": ["Naboo Settlement", "Galaxies: Towns & Cantinas", 55.8, -18.1, ["naboo_town"]],
	"mus_id_tent_corellia.mp3": ["Corellia Settlement", "Galaxies: Towns & Cantinas", 58.3, -21.9, ["corellia_town"]],
	"mus_figrin_dan_song_1.mp3": ["Figrin D'an: Song I", "Galaxies: Towns & Cantinas", 164.9, -17.6, ["cantina"]],
	"mus_figrin_dan_song_2.mp3": ["Figrin D'an: Song II", "Galaxies: Towns & Cantinas", 118.0, -14.8, ["cantina"]],
	"mus_max_rebo_song_1.mp3": ["Max Rebo Band: Song I", "Galaxies: Towns & Cantinas", 166.9, -17.8, ["cantina"]],
	"mus_max_rebo_song_2.mp3": ["Max Rebo Band: Song II", "Galaxies: Towns & Cantinas", 102.5, -14.9, ["cantina"]],
	"mus_baroque_recital_lp.mp3": ["Baroque Recital", "Galaxies: Towns & Cantinas", 124.8, -19.9, ["town"]],
	"mus_theme_anakin.mp3": ["Anakin's Theme", "Galaxies: Film Themes", 156.1, -25.5, ["theme", "naboo"]],
	"mus_theme_ep2_love.mp3": ["Across the Stars", "Galaxies: Film Themes", 146.3, -21.2, ["theme", "naboo"]],
	"mus_theme_bespin.mp3": ["Bespin", "Galaxies: Film Themes", 110.0, -22.5, ["theme", "town"]],
	"mus_theme_emperor.mp3": ["The Emperor", "Galaxies: Film Themes", 105.6, -21.9, ["theme"]],
	"mus_emperor_theme.mp3": ["The Emperor (Short)", "Galaxies: Film Themes", 53.3, -16.8, []],
	"mus_theme_ewoks.mp3": ["Ewoks", "Galaxies: Film Themes", 134.9, -21.8, ["endor"]],
	"mus_theme_force_evil.mp3": ["The Dark Side", "Galaxies: Film Themes", 130.5, -21.5, ["dathomir"]],
	"mus_theme_force_good.mp3": ["The Force", "Galaxies: Film Themes", 107.1, -19.7, ["theme", "dantooine"]],
	"mus_theme_force_neutral.mp3": ["The Force (Unaligned)", "Galaxies: Film Themes", 124.8, -27.8, ["dantooine"]],
	"mus_theme_han_leia.mp3": ["Han and Leia", "Galaxies: Film Themes", 139.0, -24.0, ["theme", "corellia"]],
	"mus_theme_jar_jar.mp3": ["Jar Jar", "Galaxies: Film Themes", 106.5, -26.5, ["naboo"]],
	"mus_theme_jawas.mp3": ["The Jawas", "Galaxies: Film Themes", 136.1, -22.4, ["tatooine"]],
	"mus_theme_luke_leia.mp3": ["Luke and Leia", "Galaxies: Film Themes", 139.5, -21.1, ["theme", "yavin4"]],
	"mus_theme_princess_leia.mp3": ["Princess Leia's Theme", "Galaxies: Film Themes", 175.9, -23.6, ["theme", "yavin4"]],
	"mus_leia_theme.mp3": ["Princess Leia (Short)", "Galaxies: Film Themes", 43.5, -16.7, []],
	"mus_theme_sith.mp3": ["The Sith", "Galaxies: Film Themes", 115.8, -26.8, ["dathomir"]],
	"mus_theme_yoda.mp3": ["Yoda's Theme", "Galaxies: Film Themes", 131.3, -22.7, ["dantooine"]],
	"mus_imperial_march_excerpt.mp3": ["The Imperial March", "Galaxies: Film Themes", 50.9, -15.6, ["theme"]],
	"mus_the_throne_room_excerpt.mp3": ["The Throne Room", "Galaxies: Film Themes", 50.7, -15.5, ["theme"]],
	"mus_exar_theme.mp3": ["Exar Kun", "Galaxies: Film Themes", 30.4, -18.8, ["yavin4"]],
	"mus_humor_a.mp3": ["Humor I", "Galaxies: Moods", 77.7, -18.1, ["town"]],
	"mus_humor_b.mp3": ["Humor II", "Galaxies: Moods", 40.7, -21.0, ["town"]],
	"mus_romance_a.mp3": ["Romance I", "Galaxies: Moods", 52.2, -16.0, ["town"]],
	"mus_romance_b.mp3": ["Romance II", "Galaxies: Moods", 85.1, -17.4, ["town"]],
	"mus_romance_c.mp3": ["Romance III", "Galaxies: Moods", 125.6, -19.0, ["town"]],
	"mus_satisfaction_a.mp3": ["Satisfaction I", "Galaxies: Moods", 59.6, -15.6, ["town"]],
	"mus_satisfaction_b.mp3": ["Satisfaction II", "Galaxies: Moods", 48.9, -17.1, ["town"]],
	"mus_celebration_a_lp.mp3": ["Celebration I", "Galaxies: Moods", 60.1, -17.2, ["town"]],
	"mus_celebration_b_lp.mp3": ["Celebration II", "Galaxies: Moods", 73.2, -19.6, ["town"]],
	"mus_combat_a_lp.mp3": ["Combat A", "Galaxies: Combat", 88.4, -13.3, ["combat"]],
	"mus_combat_b_lp.mp3": ["Combat B", "Galaxies: Combat", 41.9, -15.8, ["combat"]],
	"mus_combat_c_lp.mp3": ["Combat C", "Galaxies: Combat", 67.6, -15.5, ["combat"]],
	"mus_combat_d_lp.mp3": ["Combat D", "Galaxies: Combat", 68.7, -15.5, ["combat"]],
	"mus_combat_e_lp.mp3": ["Combat E", "Galaxies: Combat", 73.4, -18.5, ["combat"]],
	"mus_combat_f_lp.mp3": ["Combat F", "Galaxies: Combat", 59.4, -17.2, ["combat"]],
	"mus_combat_g_lp.mp3": ["Combat G", "Galaxies: Combat", 75.0, -14.8, ["combat"]],
	"mus_combat_h_lp.mp3": ["Combat H", "Galaxies: Combat", 74.0, -16.6, ["combat"]],
	"mus_combat_i_lp.mp3": ["Combat I", "Galaxies: Combat", 75.3, -17.3, ["combat"]],
	"mus_combat_j_lp.mp3": ["Combat J", "Galaxies: Combat", 71.1, -18.1, ["combat"]],
	"mus_combat_k_lp.mp3": ["Combat K", "Galaxies: Combat", 75.7, -19.4, ["combat"]],
	"mus_combat_l_lp.mp3": ["Combat L", "Galaxies: Combat", 67.7, -17.3, ["combat"]],
	"mus_combat_m_lp.mp3": ["Combat M", "Galaxies: Combat", 66.6, -15.3, ["combat"]],
	"mus_combat_n_lp.mp3": ["Combat N", "Galaxies: Combat", 63.4, -14.7, ["combat"]],
	"mus_combat_o_lp.mp3": ["Combat O", "Galaxies: Combat", 62.7, -13.4, ["combat"]],
	"mus_combat_p_lp.mp3": ["Combat P", "Galaxies: Combat", 70.5, -19.4, ["combat"]],
	"mus_combat_q_lp.mp3": ["Combat Q", "Galaxies: Combat", 68.4, -18.7, ["combat"]],
	"mus_combat_r_lp.mp3": ["Combat R", "Galaxies: Combat", 70.1, -12.4, ["combat"]],
	"mus_combat_s_lp.mp3": ["Combat S", "Galaxies: Combat", 77.8, -19.0, ["combat"]],
	"mus_combat_d_lp_alt.mp3": ["Combat D (Alternate)", "Galaxies: Combat", 73.3, -15.6, ["combat"]],
	"mus_combat_bfield_lp.mp3": ["Battlefield", "Galaxies: Combat", 70.5, -15.1, ["combat", "battle"]],
	"mus_player_v_creat_a_lp.mp3": ["Beast Fight I", "Galaxies: Combat", 31.1, -15.6, ["combat"]],
	"mus_player_v_creat_b_lp.mp3": ["Beast Fight II", "Galaxies: Combat", 20.9, -15.8, ["combat"]],
	"mus_player_v_creat_c_lp.mp3": ["Beast Fight III", "Galaxies: Combat", 57.5, -14.6, ["combat"]],
	"mus_player_v_npc_a_lp.mp3": ["Skirmish I", "Galaxies: Combat", 47.2, -15.3, ["combat"]],
	"mus_player_v_npc_b_lp.mp3": ["Skirmish II", "Galaxies: Combat", 45.5, -15.7, ["combat"]],
	"mus_player_v_npc_c_lp.mp3": ["Skirmish III", "Galaxies: Combat", 57.7, -17.0, ["combat"]],
	"mus_player_v_player_a_lp.mp3": ["Duel I", "Galaxies: Combat", 68.0, -13.1, ["combat", "battle"]],
	"mus_player_v_player_b_lp.mp3": ["Duel II", "Galaxies: Combat", 43.5, -16.6, ["combat", "battle"]],
	"mus_player_v_player_c_lp.mp3": ["Duel III", "Galaxies: Combat", 49.0, -17.9, ["combat", "battle"]],
	"mus_action_timed_quest.mp3": ["Against the Clock", "Galaxies: Combat", 113.7, -18.2, ["combat", "dungeon"]],
	"mus_space_battle_lp_01.mp3": ["Space Battle I", "Galaxies: Space", 55.2, -18.1, ["space"]],
	"mus_space_battle_lp_02.mp3": ["Space Battle II", "Galaxies: Space", 114.7, -15.2, ["space"]],
	"mus_space_battle_lp_03.mp3": ["Space Battle III", "Galaxies: Space", 40.3, -13.4, ["space"]],
	"mus_quest_theme_opening_01.mp3": ["Quest Opening I", "Galaxies: Quests & Fanfares", 76.6, -19.0, []],
	"mus_quest_theme_opening_02.mp3": ["Quest Opening II", "Galaxies: Quests & Fanfares", 27.4, -18.5, []],
	"mus_quest_escort_arrival_01.mp3": ["Escort Arrival I", "Galaxies: Quests & Fanfares", 43.1, -19.6, []],
	"mus_quest_escort_arrival_02.mp3": ["Escort Arrival II", "Galaxies: Quests & Fanfares", 32.6, -16.1, []],
	"mus_quest_boss_coming_02.mp3": ["The Boss Approaches", "Galaxies: Quests & Fanfares", 29.3, -18.8, ["dungeon"]],
	"mus_quest_theme_docking_01.mp3": ["Docking I", "Galaxies: Quests & Fanfares", 26.7, -18.1, []],
	"mus_quest_theme_docking_02.mp3": ["Docking II", "Galaxies: Quests & Fanfares", 19.5, -17.8, []],
	"mus_imp_flourish_01.mp3": ["Imperial Flourish I", "Galaxies: Quests & Fanfares", 29.4, -16.5, []],
	"mus_imp_flourish_02.mp3": ["Imperial Flourish II", "Galaxies: Quests & Fanfares", 37.9, -20.8, []],
	"mus_reb_flourish_01.mp3": ["Rebel Flourish I", "Galaxies: Quests & Fanfares", 25.1, -16.7, []],
	"mus_reb_flourish_02.mp3": ["Rebel Flourish II", "Galaxies: Quests & Fanfares", 27.0, -13.9, []],
	"mus_neutral_flourish_01.mp3": ["Neutral Flourish I", "Galaxies: Quests & Fanfares", 34.6, -16.3, []],
	"mus_neutral_flourish_02.mp3": ["Neutral Flourish II", "Galaxies: Quests & Fanfares", 34.3, -14.3, []],
	"mus_rodian_quest_accept.mp3": ["Rodian Quest", "Galaxies: Quests & Fanfares", 27.5, -18.0, []],
	"mus_rodian_quest_success.mp3": ["Rodian Victory", "Galaxies: Quests & Fanfares", 50.2, -17.9, []],
	"mus_trandoshan_quest_accept.mp3": ["Trandoshan Quest", "Galaxies: Quests & Fanfares", 22.5, -18.5, []],
	"mus_trandoshan_quest_success.mp3": ["Trandoshan Victory", "Galaxies: Quests & Fanfares", 54.1, -17.2, []],
	"mus_wookiee_quest_accept.mp3": ["Wookiee Quest", "Galaxies: Quests & Fanfares", 24.1, -19.3, []],
	"mus_wookiee_quest_success.mp3": ["Wookiee Victory", "Galaxies: Quests & Fanfares", 61.8, -17.2, []],
	"mus_kashyyyk_dead_forest.mp3": ["Dead Forest", "Galaxies: Kashyyyk", 68.6, -21.2, ["forest"]],
	"mus_kashyyyk_droid_cave.mp3": ["Droid Cave", "Galaxies: Kashyyyk", 94.2, -24.2, ["dungeon"]],
	"mus_kashyyyk_elders_hut.mp3": ["Elders' Hut", "Galaxies: Kashyyyk", 94.8, -17.1, ["forest"]],
	"mus_kashyyyk_epic_island.mp3": ["Epic Island", "Galaxies: Kashyyyk", 76.6, -18.0, ["forest"]],
	"mus_kashyyyk_oktikuti_city.mp3": ["Oktikuti City", "Galaxies: Kashyyyk", 80.6, -18.4, ["forest"]],
	"mus_kashyyyk_rodian_safari.mp3": ["Rodian Safari", "Galaxies: Kashyyyk", 124.4, -19.5, ["forest"]],
	"mus_kashyyyk_ryratt_trail.mp3": ["Ryratt Trail", "Galaxies: Kashyyyk", 83.7, -19.2, ["forest"]],
	"mus_title_lp.mp3": ["Galaxies Title", "Galaxies: Title & Intro", 115.8, -14.8, ["title"]],
	"music_autorun_lp.mp3": ["Galaxies Launcher", "Galaxies: Title & Intro", 123.3, -17.5, ["title"]],
	"intro.mp3": ["Galaxies Intro", "Galaxies: Title & Intro", 90.7, -13.5, ["title"]]
}

# Battlefront's music files' loudness (LUFS), by the number in their name.
const BF2_LOUDNESS := {
	"00a56280": -15.1, "066c4f0b": -19.8, "0b495011": -16.0, "0d74ae5a": -16.8, "0e8167df": -15.9, "10a33862": -15.8,
	"174c6489": -18.2, "1dc17d73": -16.4, "239cc1af": -16.6, "23e02131": -13.0, "25d75a97": -16.8, "2883ee93": -18.0,
	"28e26b58": -15.6, "314af236": -14.2, "341839e6": -13.6, "3a248400": -15.2, "3aea3a75": -15.8, "3d8896bf": -12.4,
	"40d5086e": -17.8, "411fdbfd": -13.4, "41665217": -18.6, "4178c7c7": -20.2, "423ce615": -20.6, "441c79ac": -13.2,
	"45611c29": -13.4, "4ae4d972": -19.7, "53ccee7c": -15.5, "54dc8899": -17.8, "563e6b99": -19.9, "59536f8d": -15.4,
	"5ae3b50d": -16.1, "5ed061b0": -20.2, "5f4f0e57": -17.5, "606637fb": -14.5, "63e96654": -16.3, "67216dad": -20.8,
	"6a8d67cf": -14.3, "6a944b14": -14.4, "6f4eb305": -18.6, "70b79cf8": -16.3, "76f7627d": -13.0, "777b0dc3": -15.9,
	"782dceff": -17.3, "7a644ad1": -17.2, "7ab64ce4": -16.9, "7bc4a87b": -17.9, "7c1dbd37": -18.7, "80c24d5e": -15.2,
	"85c53276": -15.7, "8cf1b8d9": -17.4, "8de5917a": -15.7, "9295185e": -18.6, "9408e35e": -19.5, "95989230": -17.4,
	"98f492d6": -18.8, "9a1b95a9": -15.2, "9a38249a": -15.9, "9a612888": -16.4, "9b21a964": -18.1, "9b7f2849": -18.0,
	"9d2f52fa": -17.9, "a2713034": -19.8, "aa30dfe7": -19.9, "b61b5ac0": -17.4, "b7852937": -14.3, "b78778d2": -16.4,
	"ba9f2d06": -19.0, "bf8d742e": -17.7, "bfbaf54a": -16.7, "c6c53ba2": -15.0, "cac13bb5": -16.6, "cef34a75": -14.5,
	"d01c9f63": -17.4, "d0729a40": -17.8, "d13f36b3": -17.8, "d2c986ac": -15.7, "d486d1b2": -13.6, "d4a0c155": -16.4,
	"d50259f7": -16.1, "d6d40d87": -17.2, "db64d21a": -16.7, "dc24ba41": -14.5, "dc5230e6": -16.9, "dda7eb63": -15.9,
	"df55029c": -17.8, "ea4c6452": -17.9, "eb33c5e4": -18.1, "ec0ac414": -12.4, "eda1a3dc": -15.0, "edc2d03b": -14.6,
	"ee52d218": -15.1, "ef0f2a17": -20.0, "f9dc817a": -16.6, "fa027e31": -17.4, "fa9106df": -16.2, "fd90d476": -18.4,
	"ffc36d0e": -12.9
}

const MAPS := {"cor": "Coruscant", "dag": "Dagobah", "dea": "Death Star", "end": "Endor", "fel": "Felucia",
		"geo": "Geonosis", "hot": "Hoth", "kam": "Kamino", "kas": "Kashyyyk", "mus": "Mustafar", "myg": "Mygeeto",
		"nab": "Naboo", "pol": "Polis Massa", "tan": "Tantive IV", "tat": "Tatooine", "uta": "Utapau", "yav": "Yavin 4",
		"spa": "Space"}
const PHASES := ["start", "middle", "end", "victory", "defeat"]

# Each planet's tags past its own name: the land the open world's music suits.
const PLANET_LANDS := {
	"tatooine": ["desert"], "naboo": ["grass"], "corellia": ["grass"], "talus": ["forest"], "rori": ["swamp"],
	"dantooine": ["grass"], "lok": ["desert", "gloom"], "yavin4": ["jungle", "forest"], "endor": ["forest"],
	"dathomir": ["gloom", "swamp"],
}
const PLANET_NAMES := {"tatooine": "Tatooine", "naboo": "Naboo", "corellia": "Corellia", "talus": "Talus",
		"rori": "Rori", "dantooine": "Dantooine", "lok": "Lok", "yavin4": "Yavin 4", "endor": "Endor",
		"dathomir": "Dathomir"}

var tracks: Array[Dictionary] = []   # Galaxies' in SWG's order, then Battlefront's
var by_id: Dictionary = {}           # id -> track
var cues: Dictionary = {}            # a Battlefront cue -> its tracks' ids (stings too)
var _stings: Dictionary = {}         # Battlefront's stings: id -> track (not listed)
var _pools: Dictionary = {}          # pool_key -> [[track, weight], ...]


# Reads what's there: Galaxies' files under `swg_dir`, Battlefront's
# sounds.json and music under `bf2_dir`.
func build(swg_dir := SWG_DIR, bf2_dir := BF2_DIR) -> void:
	tracks.clear()
	by_id.clear()
	cues.clear()
	_stings.clear()
	_pools.clear()
	for file: String in SWG:
		var path := swg_dir.path_join(file)
		if not FileAccess.file_exists(path):
			continue
		var row: Array = SWG[file]
		_add({"id": "swg:" + file.get_basename(), "source": "swg", "path": path, "title": row[0], "group": row[1],
				"detail": str(row[1]).trim_prefix("Galaxies: "), "length": float(row[2]),
				"gain_db": gain_for(float(row[3])), "tags": row[4]})
	_build_bf2(bf2_dir)


func _add(track: Dictionary) -> void:
	tracks.append(track)
	by_id[track["id"]] = track


func _build_bf2(dir: String) -> void:
	var json_path := dir.path_join("sounds.json")
	if not FileAccess.file_exists(json_path):
		return
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(json_path))
	if not parsed is Dictionary:
		return
	var sounds: Dictionary = (parsed as Dictionary).get("sounds", {})
	# Each music file: where it plays (sides, maps, phases, menus).
	var uses := {}  # file -> {"sides": {}, "maps": {}, "phases": {}, "menus": {}}
	var cue_files := {}
	for cue: String in sounds:
		var parts := cue.split("_")
		var menu := cue == "shell_soundtrack" or cue == "metagame_menu_music"
		var battle := parts.size() == 4 and parts[0] in ["all", "imp", "rep", "cis"] and MAPS.has(parts[1]) \
				and parts[2] == "amb" and parts[3] in PHASES
		if not menu and not battle:
			continue
		var files := []
		for clip: Dictionary in (sounds[cue] as Dictionary).get("clips", []):
			var file := str(clip.get("file", ""))
			if not file.begins_with("music/"):
				continue
			files.append(file)
			var use: Dictionary = uses.get(file, {"sides": {}, "maps": {}, "phases": {}, "menus": {}})
			uses[file] = use
			if menu:
				use["menus"][cue] = true
			else:
				use["sides"][parts[0]] = true
				use["maps"][parts[1]] = true
				use["phases"][parts[3]] = true
		if not files.is_empty():
			cue_files[cue] = files
	# Numbered within each group, in the order of the first battle each plays.
	var order := uses.keys()
	order.sort_custom(func(a: String, b: String) -> bool: return _first_use(uses[a]) + a < _first_use(uses[b]) + b)
	var counts := {}
	for file: String in order:
		var path := dir.path_join(file)
		if not FileAccess.file_exists(path):
			continue
		var use: Dictionary = uses[file]
		var length := wav_seconds(path)
		var number := file.get_file().get_basename()
		var track := {"id": "bf2:" + number, "source": "bf2", "path": path, "length": length,
				"gain_db": gain_for(float(BF2_LOUDNESS.get(number, TARGET_LUFS)))}
		if length < STING_SECONDS:
			track["title"] = "Sting"
			track["group"] = ""
			track["detail"] = ""
			track["tags"] = []
			_stings[track["id"]] = track
			by_id[track["id"]] = track
			continue
		var maps: Dictionary = use["maps"]
		var menus: Dictionary = use["menus"]
		var group := BF2_GCW
		var tags: Array = []
		if not menus.is_empty() and maps.is_empty():
			group = BF2_MENUS
			tags.append("title")
		elif maps.size() == 1 and maps.has("spa"):
			group = BF2_SPACE
		elif (use["sides"] as Dictionary).has("rep") or (use["sides"] as Dictionary).has("cis"):
			group = BF2_CW if not ((use["sides"] as Dictionary).has("all") or (use["sides"] as Dictionary).has("imp")) else BF2_GCW
		if maps.has("spa"):
			tags.append("space")
		if group == BF2_GCW and ((use["phases"] as Dictionary).has("middle") or (use["phases"] as Dictionary).has("end")):
			tags.append("battle")
		counts[group] = int(counts.get(group, 0)) + 1
		var era := {BF2_GCW: "Galactic Civil War", BF2_CW: "Clone Wars", BF2_SPACE: "Space Battle", BF2_MENUS: "Menu"}
		track["title"] = "%s %d" % [era[group], counts[group]]
		track["group"] = group
		track["detail"] = _where(use)
		track["tags"] = tags
		_add(track)
	for cue: String in cue_files:
		var ids := []
		for file: String in cue_files[cue]:
			var id := "bf2:" + (file as String).get_file().get_basename()
			if by_id.has(id):
				ids.append(id)
		if not ids.is_empty():
			cues[cue] = ids


# A sortable key for where a file first plays: its first map, then phase.
static func _first_use(use: Dictionary) -> String:
	if (use["maps"] as Dictionary).is_empty():
		return "~"  # (the menus' last)
	var maps: Array = (use["maps"] as Dictionary).keys()
	maps.sort()
	var phase := 9
	for p: String in use["phases"]:
		phase = mini(phase, PHASES.find(p))
	return "%s%d" % [maps[0], phase]


# Where a Battlefront piece plays, for the jukebox: its maps, or its menus.
static func _where(use: Dictionary) -> String:
	var names := []
	var maps: Array = (use["maps"] as Dictionary).keys()
	maps.sort()
	for m: String in maps:
		names.append(MAPS[m])
	if (use["menus"] as Dictionary).has("shell_soundtrack"):
		names.append("Title Screen")
	if (use["menus"] as Dictionary).has("metagame_menu_music"):
		names.append("Galactic Conquest")
	return ", ".join(names)


# A WAV's length in seconds from its header (its fmt and data chunks), 0 if
# it can't be read.
static func wav_seconds(path: String) -> float:
	var f := FileAccess.open(path, FileAccess.READ)
	if f == null or f.get_length() < 44 or f.get_buffer(4).get_string_from_ascii() != "RIFF":
		return 0.0
	f.get_32()
	if f.get_buffer(4).get_string_from_ascii() != "WAVE":
		return 0.0
	var bytes_per_second := 0
	while f.get_position() + 8 <= f.get_length():
		var id := f.get_buffer(4).get_string_from_ascii()
		var size := f.get_32()
		var next := f.get_position() + size + (size & 1)
		if id == "fmt ":
			f.get_16()  # format
			f.get_16()  # channels
			f.get_32()  # sample rate
			bytes_per_second = f.get_32()
		elif id == "data":
			return float(size) / bytes_per_second if bytes_per_second > 0 else 0.0
		f.seek(next)
	return 0.0


static func gain_for(lufs: float) -> float:
	return clampf(TARGET_LUFS - lufs, -MAX_GAIN_DB, MAX_GAIN_DB)


func get_track(id: String) -> Dictionary:
	return by_id.get(id, {})


# The tracks of one of GROUPS.
func group_tracks(group: String) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for t: Dictionary in tracks:
		if group == EVERYTHING or (group == ALL_SWG and t["source"] == "swg") \
				or (group == ALL_BF2 and t["source"] == "bf2") or t["group"] == group:
			out.append(t)
	return out


# Which of a context's pools it is: the same key, the same pieces to pick
# from. Contexts (music_player.gd's set_context): {"kind": "title" | "world"
# | "town" | "cantina" | "combat" | "battle" | "dungeon" | "space",
# "planet": a bake's planet ("tatooine"), "hour": the planet's hour}.
static func pool_key(context: Dictionary) -> String:
	var kind := str(context.get("kind", ""))
	var planet := str(context.get("planet", ""))
	if kind in ["world", "town"]:
		var hour := float(context.get("hour", 12.0))
		var light := "dawn" if hour >= 5.0 and hour < 8.0 else ("dusk" if hour >= 17.5 and hour < 20.5 else "day")
		return "%s:%s:%s" % [kind, planet, light]
	return "%s:%s" % [kind, planet] if kind in ["cantina", "combat"] else kind


# The pieces to pick from for a context, each with its weight: a planet's own
# and its land's pieces most often, any wilds' less, film themes now and then.
func pool(context: Dictionary) -> Array:
	var key := pool_key(context)
	if _pools.has(key):
		return _pools[key]
	var planet := str(context.get("planet", ""))
	var weights := {}  # tag -> weight
	match str(context.get("kind", "")):
		"title":
			weights = {"title": 1.0}
		"world", "town":
			weights = {"explore": 1.5, "theme": 0.4}
			for land: String in PLANET_LANDS.get(planet, []):
				weights[land] = 2.0
			weights[planet] = 3.0
			if key.ends_with(":dawn"):
				weights["dawn"] = 4.0
			elif key.ends_with(":dusk"):
				weights["dusk"] = 4.0
			if context.get("kind") == "town":
				weights["town"] = 2.5
				weights[planet + "_town"] = 4.0
				weights["explore"] = 0.5
		"cantina":
			weights = {"cantina": 1.0}
		"combat":
			weights = {"combat": 1.0}
		"battle":
			weights = {"battle": 1.0}
		"dungeon":
			weights = {"dungeon": 1.0}
		"space":
			weights = {"space": 1.0}
	var out := []
	for t: Dictionary in tracks:
		var w := 0.0
		for tag: String in t["tags"]:
			w = maxf(w, float(weights.get(tag, 0.0)))
		if w > 0.0:
			out.append([t, w])
	_pools[key] = out
	return out


# What Automatic plays from in a context, in words (the jukebox shows it).
static func describe(context: Dictionary) -> String:
	var planet := str(PLANET_NAMES.get(str(context.get("planet", "")), ""))
	match str(context.get("kind", "")):
		"title": return "Title screen"
		"world": return planet if planet != "" else "The wilds"
		"town": return ("%s, in town" % planet) if planet != "" else "In town"
		"cantina": return "Cantina"
		"combat": return "In a fight"
		"battle": return "City battle"
		"dungeon": return "Dungeon"
		"space": return "Space"
		"match": return "Battle"
	return ""
