# The jukebox, the pause menu's page (Esc, Jukebox), in Battlefront II's
# style: what's playing (back, pause, skip; shuffle; whether a battle keeps
# its own music), the playlists down the left (Automatic, the catalog's
# groups, the player's own) and the chosen one's pieces on the right.
#
# Automatic's page lists what it picks from where you are now; a piece's
# Auto mark leaves it out of Automatic everywhere. A group plays as a
# playlist. One of your own (made with a name at the bottom left) lists its
# pieces, and two more tabs list all of Galaxies' and Battlefront's to add
# or remove. Play on a row plays that piece now: a playlist's
# goes on from it; Automatic's, or one being added, is heard once and then
# what was playing goes on.
#
# Draws on and handles clicks for the pause menu `s` (a Bf2Screen), which
# keeps its state: _jb_selected (a playlist id: "auto", "group:<group>",
# "own:<name>"), _jb_tab ("list", "swg", "bf2"), _jb_scroll and
# _jb_lists_scroll (each list's first row), _jb_name (the new playlist's
# name box), _jb_feedback; and its music player, s.music.
extends RefCounted

const Bf2Screen = preload("res://ui/bf2_screen.gd")
const Catalog = preload("res://audio/music_catalog.gd")
const ROW := 24.0      # units, a row of either list
const WIDTH := 900.0   # units, at most
const HEIGHT := 560.0
const LEFT := 236.0    # the playlists column's width


static func box(s: Control) -> Rect2:
	var u: float = s.u
	return s.centered(minf(WIDTH, s.size.x / u - 20.0), HEIGHT)


static func paint(s: Control) -> void:
	var u: float = s.u
	var music: Node = s.music
	var b := box(s)
	s.frame(b)
	s.text("gamefont_large", "Jukebox", Vector2(b.get_center().x, b.position.y + 14 * u), "Center", Bf2Screen.ACCENT)
	var at := func(x: float, y: float) -> Vector2: return b.position + Vector2(x, y) * u
	var w := b.size.x / u
	_paint_now_playing(s, b, music)
	s.draw_line(at.call(20, 136), at.call(w - 20, 136), Color(Bf2Screen.DIM, 0.4), maxf(1.0, u))
	_paint_playlists(s, b, music)
	_paint_tracks(s, b, music)
	s.button(Rect2(at.call(w * 0.5 - 80, HEIGHT - 44), Vector2(160, 30) * u), s.art.localize("common.back"), "back")


static func _paint_now_playing(s: Control, b: Rect2, music: Node) -> void:
	var u: float = s.u
	var w := b.size.x / u
	var x := b.position.x + 24 * u
	var track: Dictionary = music.current()
	var controls_w := 300.0
	var text_w := (w - 48 - controls_w) * u
	s.text("gamefont_small", "Now playing", Vector2(x, b.position.y + 50 * u), "Left", Bf2Screen.DIM)
	var title := str(track.get("title", "Nothing yet")) if not music.paused else "Paused: " + str(track.get("title", ""))
	s.text("gamefont_medium", s.fit_text("gamefont_medium", title, text_w), Vector2(x, b.position.y + 68 * u), "Left",
			Bf2Screen.ACCENT)
	var from := ""
	if music.mode == "auto" or not music.playlist_playing():
		from = "Automatic: " + music.auto_label()
	else:
		from = "Playlist: " + playlist_name(music.playlist)
	var detail := str(track.get("group", ""))
	if str(track.get("detail", "")) != "" and track.get("source") == "bf2":
		detail = str(track["detail"])
	s.text("gamefont_small", s.fit_text("gamefont_small", "%s   (%s)" % [from, detail] if detail != "" else from, text_w),
			Vector2(x, b.position.y + 94 * u), "Left", Bf2Screen.DIM)
	# Where it is: a bar, and the time.
	var bar := Rect2(Vector2(x, b.position.y + 118 * u), Vector2(text_w - 90 * u, 5 * u))
	var length: float = music.length()
	var played: float = music.position()
	s.draw_rect(bar, Color(0.02, 0.03, 0.06, 0.9))
	if length > 0.0:
		s.draw_rect(Rect2(bar.position, Vector2(bar.size.x * clampf(played / length, 0.0, 1.0), bar.size.y)),
				Color(0.75, 0.85, 1.0, 0.85))
	s.draw_rect(bar, Color(0.55, 0.6, 0.7), false, maxf(1.0, u))
	s.text("gamefont_small", "%s / %s" % [clock(played), clock(length)], Vector2(bar.end.x + 10 * u, bar.position.y - 8 * u),
			"Left", Bf2Screen.DIM)
	# Back, pause, skip; shuffle; a battle's own music.
	var cx := b.end.x - (controls_w + 24) * u
	var y := b.position.y + 52 * u
	s.button(Rect2(Vector2(cx, y), Vector2(70, 28) * u), "Back", "jb_back")
	s.button(Rect2(Vector2(cx + 80 * u, y), Vector2(120, 28) * u), "Play" if music.paused else "Pause", "jb_pause")
	s.button(Rect2(Vector2(cx + 210 * u, y), Vector2(70, 28) * u), "Skip", "jb_skip")
	_toggle(s, Vector2(cx, y + 40 * u), "Shuffle", "jb_shuffle", music.shuffle, 110)
	_toggle(s, Vector2(cx + 140 * u, y + 40 * u), "Battle music", "jb_battles", music.battles_keep_music, 110)


static func _paint_playlists(s: Control, b: Rect2, music: Node) -> void:
	var u: float = s.u
	var x := b.position.x + 24 * u
	var top := b.position.y + 172 * u
	var bottom := b.end.y - 104 * u
	s.text("gamefont_small", "Playlists", Vector2(x, b.position.y + 146 * u), "Left", Bf2Screen.ACCENT)
	var ids := playlist_ids(music)
	var rows := maxi(1, int((bottom - top) / (ROW * u)))
	s._jb_lists_scroll = clampi(s._jb_lists_scroll, 0, maxi(0, ids.size() - rows))
	var playing := "auto" if not music.playlist_playing() else str(music.playlist)
	for r in rows:
		var i: int = s._jb_lists_scroll + r
		if i >= ids.size():
			break
		var id: String = ids[i]
		var label := ("> " if id == playing else "") + playlist_name(id)
		s.button(Rect2(Vector2(x, top + r * ROW * u), Vector2(LEFT - 14, ROW - 3) * u),
				s.fit_text("gamefont_small", label, (LEFT - 34) * u), "jb_sel:" + id, s._jb_selected == id)
	s.scrollbar(Rect2(x + (LEFT - 6) * u, top, 6 * u, rows * ROW * u), "_jb_lists_scroll", rows, ids.size())
	# A new playlist: its name, then Make.
	var y := b.end.y - 96 * u
	var edit: LineEdit = s._jb_name
	edit.position = Vector2(x, y)
	edit.size = Vector2(LEFT - 84, 26) * u
	s.button(Rect2(Vector2(x + (LEFT - 78) * u, y), Vector2(64, 26) * u), "Make", "jb_make", false, false,
			edit.text.strip_edges() != "")
	if str(s._jb_feedback) != "":
		s.text("gamefont_tiny", s.fit_text("gamefont_tiny", s._jb_feedback, (LEFT - 10) * u), Vector2(x, y + 30 * u), "Left",
				Bf2Screen.ACCENT)


static func _paint_tracks(s: Control, b: Rect2, music: Node) -> void:
	var u: float = s.u
	var x := b.position.x + (24 + LEFT + 16) * u
	var w := b.end.x - 24 * u - x
	var selected: String = s._jb_selected
	var own := selected.begins_with("own:")
	var tab: String = s._jb_tab if own else "list"
	var list := tracks_shown(music, selected, tab)
	var y := b.position.y + 146 * u
	# Its name, how much, and its buttons.
	s.text("gamefont_medium", s.fit_text("gamefont_medium", playlist_name(selected), w - 230 * u), Vector2(x, y - 4 * u),
			"Left", Bf2Screen.ACCENT)
	var total := 0.0
	for t: Dictionary in list:
		total += float(t["length"])
	var note := "%d pieces, %d min" % [list.size(), roundi(total / 60.0)]
	if selected == "auto":
		note = "Picked for where you are. Here: %s (%d pieces)" % [music.auto_label(), list.size()]
	elif tab != "list":
		note = "Add pieces to %s, or remove them" % playlist_name(selected)
	s.text("gamefont_tiny", s.fit_text("gamefont_tiny", note, w - 230 * u), Vector2(x, y + 20 * u), "Left", Bf2Screen.DIM)
	var playing_this: bool = (selected == "auto" and not music.playlist_playing()) \
			or (music.playlist_playing() and music.playlist == selected)
	var play_label := "Automatic" if selected == "auto" else "Play"
	s.button(Rect2(Vector2(b.end.x - (24 + 104) * u, y), Vector2(104, 26) * u), play_label, "jb_use",
			playing_this, false, not playing_this and (selected == "auto" or not music.playlist_tracks(selected).is_empty()))
	if own:
		s.button(Rect2(Vector2(b.end.x - (24 + 214) * u, y), Vector2(100, 26) * u), "Delete", "jb_delete")
		var tab_w := (w - 16 * u) / 3.0
		for i in 3:
			var tab_id: String = ["list", "swg", "bf2"][i]
			s.button(Rect2(Vector2(x + i * (tab_w + 8 * u), y + 40 * u), Vector2(tab_w, 24 * u)),
					["This playlist", "Add from Galaxies", "Add from Battlefront II"][i], "jb_tab:" + tab_id, tab == tab_id)
		y += 30 * u
	# The column heads, then the rows.
	var head_y := y + 42 * u
	var title_x := x + 32 * u
	var title_w := w * 0.46
	var from_x := title_x + title_w + 8 * u
	var len_x := x + w - 62 * u
	var from_w := len_x - from_x - 50 * u
	var auto_x := x + w - 26 * u
	s.text("gamefont_tiny", "Title", Vector2(title_x, head_y), "Left", Bf2Screen.DIM)
	s.text("gamefont_tiny", "From", Vector2(from_x, head_y), "Left", Bf2Screen.DIM)
	s.text("gamefont_tiny", "Length", Vector2(len_x, head_y), "Right", Bf2Screen.DIM)
	s.text("gamefont_tiny", "Auto", Vector2(auto_x + 9 * u, head_y), "Center", Bf2Screen.DIM)
	var top := head_y + 18 * u
	var bottom := b.end.y - 56 * u
	var rows := maxi(1, int((bottom - top) / (ROW * u)))
	s._jb_scroll = clampi(s._jb_scroll, 0, maxi(0, list.size() - rows))
	var members: Array = music.playlists.get(selected.substr(4), []) if own else []
	var current_id := str(music.current().get("id", ""))
	for r in rows:
		var i: int = s._jb_scroll + r
		if i >= list.size():
			break
		var t: Dictionary = list[i]
		var id: String = t["id"]
		var row_y := top + r * ROW * u
		if r % 2 == 1:
			s.draw_rect(Rect2(Vector2(x, row_y - 1 * u), Vector2(w, ROW * u)), Color(1, 1, 1, 0.035))
		s.button(Rect2(Vector2(x, row_y), Vector2(26, ROW - 4) * u), ">", "jb_play:" + id, id == current_id)
		var color := Bf2Screen.ACCENT if id == current_id else Bf2Screen.TEXT
		var text_y := row_y + 2 * u
		var title_room := title_w - (70 * u if own else 0.0)
		s.text("gamefont_small", s.fit_text("gamefont_small", str(t["title"]), title_room), Vector2(title_x, text_y), "Left",
				color)
		var from := str(t["detail"]) if t["source"] == "bf2" else str(t["group"]).trim_prefix("Galaxies: ")
		s.text("gamefont_small", s.fit_text("gamefont_small", from, from_w), Vector2(from_x, text_y), "Left", Bf2Screen.DIM)
		s.text("gamefont_small", clock(float(t["length"])), Vector2(len_x, text_y), "Right", Bf2Screen.DIM)
		if own:
			var member := members.has(id)
			s.button(Rect2(Vector2(title_x + title_w - 64 * u, row_y), Vector2(62, ROW - 4) * u), "Remove" if member else "Add",
					"jb_in:" + id, member and tab != "list")
		var allowed: bool = not music.never_auto.has(id)
		var mark := Rect2(Vector2(auto_x, row_y + 1 * u), Vector2(18, 18) * u)
		s.art.draw_icon(s, "bf2_radiobutton_on" if allowed else "bf2_radiobutton_off", mark)
		s.region(mark.grow(3 * u), "jb_auto:" + id)
	if list.is_empty():
		var empty := "Nothing here yet: add pieces from the tabs above." if own else "Nothing to play here."
		s.text("gamefont_small", empty, Vector2(x + w * 0.5, top + 20 * u), "Center", Bf2Screen.DIM)
	s.scrollbar(Rect2(x + w + 10 * u, top, 6 * u, rows * ROW * u), "_jb_scroll", rows, list.size())


static func _toggle(s: Control, at: Vector2, label: String, id: String, on: bool, width: float) -> void:
	var u: float = s.u
	s.text("gamefont_small", label, at + Vector2(0, 2) * u, "Left", Bf2Screen.TEXT)
	s.art.draw_icon(s, "bf2_radiobutton_on" if on else "bf2_radiobutton_off", Rect2(at + Vector2(width - 22, -2) * u,
			Vector2(20, 20) * u))
	s.region(Rect2(at - Vector2(0, 4) * u, Vector2(width + 4, 26) * u), id)


# The playlists down the left: Automatic, the catalog's groups (those with
# pieces), the player's own.
static func playlist_ids(music: Node) -> Array:
	var ids := ["auto"]
	for group: String in Catalog.GROUPS:
		if not music.catalog.group_tracks(group).is_empty():
			ids.append("group:" + group)
	for own_name: String in music.own_names():
		ids.append("own:" + own_name)
	return ids


static func playlist_name(id: String) -> String:
	if id == "auto":
		return "Automatic"
	if id.begins_with("group:"):
		return id.substr(6)
	if id.begins_with("own:"):
		return id.substr(4)
	return ""


# The pieces on the right: Automatic's pool here, a playlist's, or (adding
# to one of your own) all of one game's.
static func tracks_shown(music: Node, selected: String, tab: String) -> Array[Dictionary]:
	if selected == "auto":
		var pool: Array[Dictionary] = music.auto_pool()
		pool.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return str(a["title"]) < str(b["title"]))
		return pool
	if tab == "swg":
		return music.catalog.group_tracks(Catalog.ALL_SWG)
	if tab == "bf2":
		return music.catalog.group_tracks(Catalog.ALL_BF2)
	return music.playlist_tracks(selected)


static func clock(seconds: float) -> String:
	var s := maxi(0, int(seconds))
	return "%d:%02d" % [s / 60, s % 60]


# A click on the page: handled, true; false if it was none of the jukebox's.
static func click(s: Control, id: String) -> bool:
	var music: Node = s.music
	if music == null or not id.begins_with("jb_"):
		return false
	match id:
		"jb_back":
			music.back()
		"jb_pause":
			music.toggle_pause()
		"jb_skip":
			music.skip()
		"jb_shuffle":
			music.set_shuffle(not music.shuffle)
		"jb_battles":
			music.set_battles_keep_music(not music.battles_keep_music)
		"jb_use":
			if s._jb_selected == "auto":
				music.set_mode_auto()
			else:
				music.play_playlist(s._jb_selected)
		"jb_make":
			var made: String = (s._jb_name as LineEdit).text.strip_edges()
			if music.create_playlist(made):
				s._jb_selected = "own:" + made.left(32)
				s._jb_tab = "swg"
				s._jb_scroll = 0
				(s._jb_name as LineEdit).text = ""
				s._jb_feedback = "Made. Now add pieces to it."
				s._jb_lists_scroll = playlist_ids(music).size()  # (scrolled to it: it's last)
			else:
				s._jb_feedback = "There's one called that already." if made != "" else ""
		"jb_delete":
			if s._jb_selected.begins_with("own:"):
				music.delete_playlist(s._jb_selected.substr(4))
				s._jb_feedback = "Deleted %s." % s._jb_selected.substr(4)
				s._jb_selected = "auto"
				s._jb_scroll = 0
		_:
			var arg := id.substr(id.find(":") + 1)
			if id.begins_with("jb_sel:"):
				s._jb_selected = arg
				s._jb_tab = "list"
				s._jb_scroll = 0
				s._jb_feedback = ""
			elif id.begins_with("jb_tab:"):
				s._jb_tab = arg
				s._jb_scroll = 0
			elif id.begins_with("jb_play:"):
				var selected: String = s._jb_selected
				var in_list: bool = selected.begins_with("group:") or (selected.begins_with("own:") and s._jb_tab == "list")
				music.play_track(arg, selected if in_list else "")
			elif id.begins_with("jb_in:"):
				if s._jb_selected.begins_with("own:"):
					music.toggle_in_playlist(s._jb_selected.substr(4), arg)
			elif id.begins_with("jb_auto:"):
				music.set_never_auto(arg, not music.never_auto.has(arg))
			else:
				return false
	s.queue_redraw()
	return true
