# Bug report 202: other real players' names over their heads, in Battlefront
# II's HUD font, and your own if you ask for it. Checks (GameSession's tags,
# kept out of the tree as scoped_marker_size_test keeps it):
#  - a real player gets a name tag in the HUD font (gamefont_small), in
#    their overhead stack (OverheadStack: over their hologram, and over a
#    GM's mark, which still shows; overhead_stack_test checks the stacking);
#  - a bot (a hub's or a match's) and a bandit don't, with their hologram up;
#    without one, as before, their name in their side's color;
#  - its color: white for anyone, green grouped or on your PvP side, red
#    flagged against you; in a match a teammate's blue, an enemy's none;
#  - none over the dead, the cloaked or a spectator, nor far off (farther
#    through a scope);
#  - Show My Name: your own over your head in third person, never in first,
#    off by default, saved and loaded with the settings, toggled in options.
#   godot --headless --path game --script res://tests/player_name_tags_test.gd
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const BattleUI = preload("res://scenes/battle_ui.gd")
const Settings = preload("res://ui/settings.gd")
const OptionsView = preload("res://ui/options_view.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")

const HOLO := 2.25

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


static func _remote(id: int, name: String, bot := false, kind := 0, team := -1) -> Dictionary:
	return {"id": id, "look": 0, "actor_kind": kind, "bot": bot, "team": team, "name": name, "alive": true,
			"pvp_side": -1, "gm": false, "ghost": false}


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.current = true
	camera.fov = 65.0
	camera.set_meta(TeamTags.UNZOOMED_FOV, 65.0)
	var session := GameSession.new()
	session._camera = camera

	var art: RefCounted = Bf2Art.load_from(GameSession.HUD_DIR)
	_check(art != null and art.has_font(GameSession.NAME_FONT), "the HUD's art and its %s are exported" % GameSession.NAME_FONT)

	# A real player 12 m off, their hologram up.
	var body := Node3D.new()
	world.add_child(body)
	body.position = Vector3(0, 0, -12)
	var player := {"model": body, "eye_height": 1.6}
	var remote := _remote(5, "Rewhymo")
	_check(GameSession.is_real_player(remote), "a player is a real player")
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	var tag: Label3D = player.get("tag")
	_check(tag != null and tag.visible and tag.text == "Rewhymo", "a real player: named over their head (%s)" %
			(tag.text if tag != null else "none"))
	var font := tag.font as FontFile if tag != null else null
	_check(font != null and font == GameSession._hud_font and font.fixed_size == int(art.line_height(GameSession.NAME_FONT)),
			"in the HUD's font (%s, a %d-pixel bitmap)" % [GameSession.NAME_FONT, font.fixed_size if font != null else -1])
	var shadow: Label3D = player.get("tag_shadow")
	_check(shadow != null and shadow.visible and shadow.text == "Rewhymo" and shadow.offset == tag.offset + GameSession.NAME_SHADOW
			and shadow.modulate.r == 0.0, "with the HUD's drop shadow under it")
	_check(tag.modulate.is_equal_approx(GameSession.NAME_NEUTRAL), "anyone in the open world: white (%s)" % tag.modulate)
	OverheadStack.layout_all()
	_check(OverheadStack.holds(tag) and tag.global_position.y > HOLO - 0.01,
			"in their overhead stack, at their hologram's height with nothing drawn to measure (its foot %.2f m up)"
			% tag.global_position.y)
	_check(is_equal_approx(tag.pixel_size, GameSession.TAG_PIXEL_SIZE), "at the tags' pixel size")
	var plain_height := tag.global_position.y

	# A GM: the name over their mark, and the mark still shows.
	remote["gm"] = true
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	session._gm_tag(player, true, HOLO + GameSession.GM_OVER)
	var gm: Label3D = player.get("gm_tag")
	_check(gm != null and gm.visible and gm.text == "GM", "a GM's mark still shows")
	OverheadStack.layout_all()
	_check(tag.global_position.y > gm.global_position.y, "the name over the GM's mark (its foot %.2f m vs the mark's middle %.2f m)" %
			[tag.global_position.y, gm.global_position.y])
	remote["gm"] = false
	session._gm_tag(player, false, HOLO + GameSession.GM_OVER)
	_check(not gm.visible, "not a GM: no mark")

	# Its colors.
	remote["pvp_side"] = 1
	session._tag_remote(5, player, remote, false, 0, false, HOLO, true, false)
	_check(tag.visible and tag.modulate.is_equal_approx(BattleUI.ENEMY_COLOR), "flagged against you: red")
	session._tag_remote(5, player, remote, false, 1, false, HOLO, true, false)
	_check(tag.modulate.is_equal_approx(GameSession.NAME_FRIEND), "on your PvP side: green")
	remote["pvp_side"] = -1
	session._tag_group[5] = true
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	_check(tag.modulate.is_equal_approx(GameSession.NAME_FRIEND), "grouped with you: green")
	session._tag_group.clear()
	session._tag_remote(5, player, remote, true, -1, true, HOLO, true, false)
	_check(tag.visible and tag.modulate.is_equal_approx(BattleUI.FRIEND_COLOR), "a match's teammate: their side's blue")
	session._tag_remote(5, player, remote, false, -1, true, HOLO, true, false)
	_check(not tag.visible, "a match's enemy player: their insignia only, as Battlefront's")

	# Hidden: dead, cloaked, spectating; far off.
	for hidden: Array in [["alive", false, "dead"], ["ghost", true, "a city battle's spectator"]]:
		var r := remote.duplicate()
		r[hidden[0]] = hidden[1]
		session._tag_remote(5, player, r, false, -1, false, HOLO, true, false)
		_check(not tag.visible, "none over one %s" % hidden[2])
	session._cloaked[5] = true
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	_check(not tag.visible, "none over one cloaked")
	session._cloaked.clear()
	body.position = Vector3(0, 0, -(GameSession.NAME_RANGE + 20.0))
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	_check(not tag.visible, "none %.0f m off" % (GameSession.NAME_RANGE + 20.0))
	camera.fov = 9.1  # (8x)
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	_check(tag.visible and absf(tag.pixel_size - GameSession.TAG_PIXEL_SIZE / TeamTags.zoom_of(camera)) < 1e-7,
			"through an 8x scope, read there, as big on screen as unzoomed")
	camera.fov = 65.0
	body.position = Vector3(0, 0, -(GameSession.NAME_FULL_RANGE + GameSession.NAME_RANGE) * 0.5)
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	_check(tag.visible and tag.modulate.a > 0.3 and tag.modulate.a < 0.7, "fading out between %.0f and %.0f m (alpha %.2f)" %
			[GameSession.NAME_FULL_RANGE, GameSession.NAME_RANGE, tag.modulate.a])
	body.position = Vector3(0, 0, -12)
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, false)
	OverheadStack.layout_all()
	_check(tag.visible and is_equal_approx(tag.modulate.a, 1.0) and is_equal_approx(tag.global_position.y, plain_height),
			"near again: in full, where it was")
	# Riding: their vehicle wears the hologram, so over their head.
	session._tag_remote(5, player, remote, false, -1, false, HOLO, true, true)
	OverheadStack.layout_all()
	_check(tag.visible and is_equal_approx(tag.global_position.y, 1.6 + 0.65), "riding: over their head")

	# Bots and the rest: as they were (only where no hologram marks them).
	for other: Array in [[_remote(6, "TK-421", true), "a bot"], [_remote(7, "Valarian thug", false, 3), "a bandit"],
			[_remote(8, "Wookiee", true, 0, GameSession.NATIVES_TEAM), "a native"]]:
		var r: Dictionary = other[0]
		var who := Node3D.new()
		world.add_child(who)
		who.position = Vector3(2, 0, -12)
		var character := {"model": who, "eye_height": 1.6}
		_check(not GameSession.is_real_player(r), "%s isn't a real player" % other[1])
		session._tag_remote(int(r["id"]), character, r, false, -1, false, HOLO, true, false)
		var t: Label3D = character.get("tag")
		_check(t != null and not t.visible, "%s, its hologram up: no name tag" % other[1])
		session._tag_remote(int(r["id"]), character, r, true, -1, true, HOLO, true, false)
		_check(not t.visible, "%s, a match's teammate: no name tag" % other[1])
		session._tag_remote(int(r["id"]), character, r, false, -1, false, HOLO, false, false)
		_check(t.visible and t.text == str(r["name"]) and t.modulate.is_equal_approx(BattleUI.ENEMY_COLOR),
				"%s with no hologram: its name, as before" % other[1])

	# Show My Name.
	var settings := Settings.new()
	_check(not settings.show_own_name, "Show My Name: off by default")
	session._settings = settings
	var own_body := Node3D.new()
	world.add_child(own_body)
	own_body.position = Vector3(0, 0, -4)
	session._own = {"model": own_body, "eye_height": 1.6}
	var own := {"alive": true, "name": "Landon", "ghost": false}
	session._view_from_eyes = false
	session._update_own_tag(own)
	var own_tag: Label3D = session._own.get("tag")
	_check(own_tag == null or not own_tag.visible, "off: no name over your own head")
	settings.show_own_name = true
	session._update_own_tag(own)
	own_tag = session._own.get("tag")
	_check(own_tag != null and own_tag.visible and own_tag.text == "Landon" and own_tag.font == GameSession._hud_font,
			"on, in third person: your name over your head, in the HUD's font")
	session._view_from_eyes = true
	session._update_own_tag(own)
	_check(not own_tag.visible, "on, in first person: never")
	session._view_from_eyes = false
	session._update_own_tag(own)
	_check(own_tag.visible, "back in third person: shown again")
	own["alive"] = false
	session._update_own_tag(own)
	_check(not own_tag.visible, "dead: hidden")
	own["alive"] = true
	settings.show_own_name = false
	session._update_own_tag(own)
	_check(not own_tag.visible, "turned off: hidden")

	# Saved and loaded with the settings, and toggled in the options.
	settings.path = "user://player_name_tags_test.cfg"
	settings.show_own_name = true
	settings.save_file()
	var loaded := Settings.new()
	loaded.path = settings.path
	loaded.load_file()
	_check(loaded.show_own_name, "saved on, loaded on")
	settings.show_own_name = false
	settings.save_file()
	loaded = Settings.new()
	loaded.path = settings.path
	loaded.show_own_name = true
	loaded.load_file()
	_check(not loaded.show_own_name, "saved off, loaded off")
	OptionsView.click(null, "toggle:show_own_name", Vector2.ZERO, loaded)
	_check(loaded.show_own_name, "the options' Show My Name toggle turns it on")
	OptionsView.click(null, "toggle:show_own_name", Vector2.ZERO, loaded)
	_check(not loaded.show_own_name, "and off")
	DirAccess.remove_absolute(ProjectSettings.globalize_path(settings.path))

	session.free()
	world.queue_free()
	print("player_name_tags_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
