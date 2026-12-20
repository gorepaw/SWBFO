# Checks for the pause menu's Jukebox page (game/ui/jukebox_view.gd) and its
# main page's exits, with the real music player and catalog:
# 1. The main page: Jukebox; Exit to Title Screen (asks to leave) and Exit
#    to Desktop (asks to quit), in the world and in a match.
# 2. The jukebox opens on Automatic, listing what it picks here; its Auto
#    marks take a piece out of Automatic.
# 3. A group plays as a playlist; a row's play plays that piece.
# 4. A playlist of your own: made with a name, filled from the Galaxies and
#    Battlefront tabs, taken from, played, deleted.
# 5. The controls: pause, skip, shuffle, a battle's own music.
# Pass a path as the first user argument to save a screenshot of the page
# (a second: of the main page).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const PauseMenu = preload("res://ui/pause_menu.gd")
const Settings = preload("res://ui/settings.gd")
const MusicPlayer = preload("res://audio/music_player.gd")
const Catalog = preload("res://audio/music_catalog.gd")
const CONFIG := "user://jukebox_test.cfg"

var _menu: PauseMenu
var _music: MusicPlayer
var _shot := ""
var _main_shot := ""
var _frames := 0
var _failures := 0
var _asked: Array = []
var _ran := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		push_error("FAILED: " + what)


# The page drawn again, its clickable ids.
func _ids() -> Array:
	_menu.queue_redraw()
	await process_frame
	await process_frame
	return _menu._regions.map(func(r: Dictionary) -> String: return r["id"])


func _settle() -> void:
	for i in 400:
		_music._process(0.02)
		if _music._loads.is_empty():
			return
		OS.delay_msec(5)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	_main_shot = args[1] if args.size() > 1 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	DirAccess.remove_absolute(ProjectSettings.globalize_path(CONFIG))


func _run() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var settings := Settings.new()
	for action: Array in Settings.ACTIONS:
		settings.bindings[action[0]] = action[2]
	var catalog := Catalog.new()
	catalog.build()
	_music = MusicPlayer.new(catalog, CONFIG)
	root.add_child(_music)
	_music.set_process(false)
	_music.set_context({"kind": "world", "planet": "tatooine", "hour": 12.0})
	_settle()
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_menu = PauseMenu.new(art)
	_menu.settings = settings
	_menu.music = _music
	layer.add_child(_menu)
	_menu.leave_requested.connect(func() -> void: _asked.append("title"))
	_menu.quit_requested.connect(func() -> void: _asked.append("desktop"))
	_menu.open()

	# 1. The main page.
	var ids := await _ids()
	_check(ids.has("jukebox") and ids.has("leave") and ids.has("desktop") and not ids.has("return"), "the main page: %s" % [ids])
	_menu.in_match = true
	_menu.can_return = true
	ids = await _ids()
	_check(ids.has("return") and ids.has("leave") and ids.has("jukebox"), "in a match: Leave Match too")
	_menu._on_click("leave", Vector2.ZERO)
	_menu._on_click("desktop", Vector2.ZERO)
	_check(_asked == ["title", "desktop"], "Exit to Title Screen, then Exit to Desktop: %s" % [_asked])
	_menu.in_match = false
	_menu.can_return = false

	# 2. Automatic.
	_menu._on_click("jukebox", Vector2.ZERO)
	_check(_menu._page == "jukebox" and _menu._jb_selected == "auto" and _menu._jb_name.visible, "opens on Automatic")
	ids = await _ids()
	_check(ids.has("jb_sel:auto") and ids.has("jb_sel:group:" + Catalog.EVERYTHING) and ids.has("_jb_lists_scroll".insert(0, "scrollbar:")),
			"the playlists listed, a scroll bar for the rest")
	_menu._jb_lists_scroll = 99
	_check((await _ids()).has("jb_sel:group:" + Catalog.BF2_MENUS), "scrolled: the last of them")
	_menu._jb_lists_scroll = 0
	_check(ids.has("jb_play:swg:mus_theme_tatooine") or _music.auto_pool().size() > 14, "Automatic's pieces here listed")
	_check(ids.has("jb_pause") and ids.has("jb_skip") and ids.has("jb_back") and ids.has("jb_shuffle") and ids.has("jb_battles"),
			"the controls")
	var first_row: String = ids.filter(func(id: String) -> bool: return id.begins_with("jb_auto:"))[0]
	_menu._on_click(first_row, Vector2.ZERO)
	_check(_music.never_auto.has(first_row.substr(8)), "an Auto mark off: never in Automatic")
	_menu._on_click(first_row, Vector2.ZERO)
	_check(not _music.never_auto.has(first_row.substr(8)), "and on again")

	# 3. A group as a playlist; a row's play.
	_menu._on_click("jb_sel:group:Galaxies: Film Themes", Vector2.ZERO)
	ids = await _ids()
	_check(ids.has("jb_use") and ids.has("jb_play:swg:mus_theme_anakin"), "a group's pieces")
	_menu._on_click("jb_play:swg:mus_theme_yoda", Vector2.ZERO)
	_settle()
	_check(_music.current()["id"] == "swg:mus_theme_yoda" and _music.mode == "playlist"
			and _music.playlist == "group:Galaxies: Film Themes", "a row's piece plays, the group goes on from it")
	_menu._on_click("jb_sel:auto", Vector2.ZERO)
	_menu._on_click("jb_use", Vector2.ZERO)
	_settle()
	_check(_music.mode == "auto" and not _music.playlist_playing(), "Automatic again")

	# 4. One of your own.
	_menu._jb_name.text = "Cantina Night"
	_menu._on_click("jb_make", Vector2.ZERO)
	_check(_menu._jb_selected == "own:Cantina Night" and _menu._jb_tab == "swg" and _music.playlists.has("Cantina Night"),
			"made, and its Galaxies tab shown")
	_menu._jb_name.text = "Cantina Night"
	_menu._on_click("jb_make", Vector2.ZERO)
	_check(_menu._jb_feedback.begins_with("There's one"), "not twice")
	ids = await _ids()
	_check(ids.has("jb_in:swg:mus_theme_tatooine") and ids.has("jb_tab:list") and ids.has("jb_delete"), "its tabs and + buttons")
	_menu._on_click("jb_in:swg:mus_figrin_dan_song_1", Vector2.ZERO)
	_menu._on_click("jb_in:swg:mus_max_rebo_song_1", Vector2.ZERO)
	_menu._on_click("jb_tab:bf2", Vector2.ZERO)
	var bf2_first: Dictionary = catalog.group_tracks(Catalog.ALL_BF2)[0]
	_check((await _ids()).has("jb_in:" + bf2_first["id"]), "Battlefront's to add from")
	_menu._on_click("jb_in:" + bf2_first["id"], Vector2.ZERO)
	_menu._on_click("jb_tab:list", Vector2.ZERO)
	ids = await _ids()
	_check(_music.playlists["Cantina Night"] == ["swg:mus_figrin_dan_song_1", "swg:mus_max_rebo_song_1", bf2_first["id"]]
			and ids.has("jb_play:" + bf2_first["id"]), "filled from both games")
	_menu._on_click("jb_in:swg:mus_max_rebo_song_1", Vector2.ZERO)
	_check(_music.playlists["Cantina Night"].size() == 2, "taken out")
	_menu._on_click("jb_use", Vector2.ZERO)
	_settle()
	_check(_music.playlist_playing() and _music.playlist == "own:Cantina Night"
			and _music.playlists["Cantina Night"].has(_music.current()["id"]), "played")

	# 5. The controls.
	_menu._on_click("jb_pause", Vector2.ZERO)
	_check(_music.paused, "paused")
	_menu._on_click("jb_pause", Vector2.ZERO)
	_check(not _music.paused, "and playing again")
	var before: String = _music.current()["id"]
	_menu._on_click("jb_skip", Vector2.ZERO)
	_settle()
	_check(_music.current()["id"] != before, "skipped")
	var shuffle := _music.shuffle
	_menu._on_click("jb_shuffle", Vector2.ZERO)
	_check(_music.shuffle != shuffle, "shuffle")
	_menu._on_click("jb_battles", Vector2.ZERO)
	_check(not _music.battles_keep_music, "a battle's own music, off")
	_menu._on_click("jb_battles", Vector2.ZERO)
	# Seen with a long list, scrolled a little, its own playlist kept.
	_music.create_playlist("Space")
	_menu._on_click("jb_sel:own:Cantina Night", Vector2.ZERO)
	_menu._on_click("jb_tab:swg", Vector2.ZERO)
	_menu._jb_scroll = 30
	_menu._jb_name.text = ""
	_ran = true


func _process(_delta: float) -> bool:
	if _frames == 0:
		_frames = 1
		_run()
		return false
	if not _ran:
		return false
	_frames += 1
	if _frames < 5:
		return false
	if _frames == 5:
		if _shot != "":
			root.get_viewport().get_texture().get_image().save_png(_shot)
			print("saved ", _shot)
		_menu._on_click("back", Vector2.ZERO)
		_check(_menu._page == "main" and not _menu._jb_name.visible, "back to the main page")
		return false
	if _frames < 8:
		return false
	if _main_shot != "":
		root.get_viewport().get_texture().get_image().save_png(_main_shot)
		print("saved ", _main_shot)
	_music.delete_playlist("Cantina Night")
	_music.delete_playlist("Space")
	DirAccess.remove_absolute(ProjectSettings.globalize_path(CONFIG))
	print("jukebox_test: %s" % ("all passed" if _failures == 0 else "%d failed" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
