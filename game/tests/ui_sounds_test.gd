# The interface's sounds (game/audio/ui_sounds.gd): every cue names a sound
# the import has (a Battlefront sound in sounds.json, a Galaxies file under
# imported_assets/audio/swg), a frame's cues play once each with a screen
# opening silencing the close under it, notices pick their cue by kind, the
# Galaxies UI skin's menu cues are Galaxies' (docs/GALAXIES_UI_SKIN.md), the
# screens that play them still load, and a click whose own frame disposes
# the game's audio (the pause menu's Exit to Title Screen) plays nothing into
# its freed players: the release build died on that, an integer `% 0` in
# Bf2Audio's emptied 2D pool (the editor only logs it).
#
#   godot --headless --path game --script res://tests/ui_sounds_test.gd
extends SceneTree

const Bf2Audio = preload("res://audio/bf2_audio.gd")
const UiSounds = preload("res://audio/ui_sounds.gd")
const Bf2Screen = preload("res://ui/bf2_screen.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const BattleUI = preload("res://scenes/battle_ui.gd")
const MainMenu = preload("res://scenes/main_menu.gd")
const GameSession = preload("res://scenes/game_session.gd")

# Counts what UiSounds asks Bf2Audio to play.
class FakeAudio:
	extends RefCounted
	var played: Array[String] = []
	func play_2d(sound_name: String, _volume_scale := 1.0) -> void:
		played.append(sound_name)
	func play_file_2d(path: String, _volume_db := 0.0) -> void:
		played.append(path.get_file())

var _failures := 0
var _frame := 0
var _fake := FakeAudio.new()
var _real: RefCounted = null  # a real Bf2Audio, disposed mid-frame at the end


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _initialize() -> void:
	var audio := Bf2Audio.new(root, "res://imported_assets/audio")
	_real = audio
	for cue: StringName in UiSounds.GALAXIES_CUES:
		_check(UiSounds.CUES.has(cue), "the Galaxies skin's %s stands in for a cue" % cue)
		var spec: Array = UiSounds.GALAXIES_CUES[cue]
		_check(str(spec[0]) == "swg", "the Galaxies skin's %s is a Galaxies sound" % cue)
		_check(FileAccess.file_exists(UiSounds.SWG_DIR + str(spec[1])), "skin %s: Galaxies' %s is extracted" % [cue, spec[1]])
		_check(FileAccess.get_file_as_string("res://audio/swg_audio_files.txt").contains("sample/" + str(spec[1])),
				"skin %s: %s is in swg_audio_files.txt" % [cue, spec[1]])
	for cue: StringName in UiSounds.CUES:
		var spec: Array = UiSounds.CUES[cue]
		if str(spec[0]) == "bf2":
			_check(audio.has_sound(str(spec[1])), "%s: Battlefront's %s is in sounds.json" % [cue, spec[1]])
		else:
			var files: Array = spec[1] if spec[1] is Array else [spec[1]]
			for f: String in files:
				_check(FileAccess.file_exists(UiSounds.SWG_DIR + f), "%s: Galaxies' %s is extracted" % [cue, f])
				_check(FileAccess.get_file_as_string("res://audio/swg_audio_files.txt").contains("sample/" + f),
						"%s: %s is in swg_audio_files.txt" % [cue, f])
	_check(Bf2Screen != null and HubUI != null and BattleUI != null and MainMenu != null and GameSession != null,
			"the screens load")
	_check(UiSounds.for_notice("Purchased Stimpack A (-120 Cr)", &"feed") == &"credits", "a purchase sounds like credits")
	_check(UiSounds.for_notice("Sold 3 junk item(s) for 45 Cr", &"feed") == &"credits", "a sale sounds like credits")
	_check(UiSounds.for_notice("Quest accepted: The Krayt's Pearl", &"feed") == &"quest_accepted", "a quest taken")
	_check(UiSounds.for_notice("Quest complete: The Krayt's Pearl", &"feed") == &"quest_complete", "a quest done")
	_check(UiSounds.for_notice("Mission failed: Bounty (timed out)", &"feed") == &"quest_failed", "a mission failed")
	_check(UiSounds.for_notice("You can't carry any more", &"feed") == &"feed", "anything else is the feed's")
	# One frame: closing the old screen then opening a shop, a click twice.
	UiSounds.setup(_fake)
	UiSounds.play(&"close")
	UiSounds.play(&"shop")
	UiSounds.play(&"click")
	UiSounds.play(&"click")


func _process(_delta: float) -> bool:
	_frame += 1
	if _frame == 2:
		_check(not _fake.played.has("shell_menu_exit"), "an opening screen silences the close under it")
		_check(_fake.played.count("shell_menu_accept") == 1, "a cue plays once a frame (%s)" % [_fake.played])
		_check(_fake.played.has("ui_select_popup.wav"), "the shop's sound plays")
		_fake.played.clear()
		UiSounds.play(&"close")
	elif _frame == 4:
		_check(_fake.played == ["shell_menu_exit"], "a close alone plays (%s)" % [_fake.played])
		# In the Galaxies skin the menus click and close as Galaxies' did.
		_fake.played.clear()
		UiSounds.galaxies = true
		UiSounds.play(&"click")
		UiSounds.play(&"terminal")
	elif _frame == 6:
		UiSounds.galaxies = false
		_check(_fake.played.has("ui_select_popup.wav") and _fake.played.has("ui_select_info.wav")
				and not _fake.played.has("shell_menu_accept"), "the Galaxies skin's click (%s)" % [_fake.played])
		# Exit to Title Screen: the click is queued, then the session leaves in
		# the same frame and disposes its audio; the title screen sets up its own.
		_fake.played.clear()
		UiSounds.setup(_real)
		UiSounds.play(&"click")
		_real.dispose()
		_check(UiSounds._audio == null and UiSounds._pending.is_empty(),
				"disposing the game's audio drops it from UiSounds, and its queued click")
	elif _frame == 8:
		_check(_real._next_2d_player() == null and _real._acquire_3d_player(Vector3.ZERO, Vector3.ZERO) == null,
				"a disposed Bf2Audio hands out no players")
		# Played into anyway, it stays quiet (no `% 0`, no freed player).
		_real.play_2d("shell_menu_accept")
		_real.play_file_2d(UiSounds.SWG_DIR + "ui_select_popup.wav")
		_real.play_3d("shell_menu_accept", Vector3.ZERO, Vector3.ZERO)
		_real.play_file_3d(UiSounds.SWG_DIR + "ui_select_popup.wav", Vector3.ZERO, Vector3.ZERO)
		UiSounds.setup(_fake)
		UiSounds.play(&"close")
	elif _frame == 10:
		_check(_fake.played == ["shell_menu_exit"], "the next screen's audio gets only its own cues (%s)" % [_fake.played])
		print("ui_sounds_test: ", "PASS" if _failures == 0 else "%d FAILED" % _failures)
		quit(1 if _failures > 0 else 0)
	return false
