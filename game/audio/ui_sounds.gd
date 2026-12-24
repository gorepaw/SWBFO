# The interface's little sounds: clicks, screens opening and closing, the
# notices, terminals and shops. Each cue is one of Battlefront II's menu sounds
# (its name in sounds.json, from core.lvl) or a Galaxies sample (a file under
# imported_assets/audio/swg, listed in game/audio/swg_audio_files.txt). To
# change a sound, change its line in CUES.
#
#   const UiSounds = preload("res://audio/ui_sounds.gd")
#   UiSounds.setup(bf2_audio)   # once, with the game's Bf2Audio
#   UiSounds.play(&"click")
#
# Cues asked for in one frame play together at its end, except that a screen
# opening silences the one closing under it (a toggle closes what was open,
# then opens its own), and each cue plays at most once a frame.
extends RefCounted

const SWG_DIR := "res://imported_assets/audio/swg/"
# cue -> [source, sound(s), dB]. "bf2": a Battlefront sound by name (its own
# gain and pitch apply); "swg": a Galaxies file, or a list of them (one at
# random each time).
const CUES := {
	# Menus (Battlefront II's own, as its shell and pause menu play them).
	&"hover": ["bf2", "shell_select_change", 0.0],      # the highlight moving onto a button
	&"click": ["bf2", "shell_menu_accept", 0.0],        # a button pressed
	&"select_unit": ["bf2", "shell_select_unit", 0.0],  # a loadout or command post picked (spawn screen)
	&"open": ["bf2", "shell_menu_enter", 0.0],          # a screen of your own opening (quest log, map...)
	&"close": ["bf2", "shell_menu_exit", 0.0],          # a screen closing
	&"error": ["bf2", "shell_menu_error", 0.0],         # a button that can't be pressed
	# What you use in the world (Galaxies).
	&"terminal": ["swg", "ui_select_info.wav", -4.0],   # a terminal: war, mission, bank, bazaar, travel, gambling...
	&"shop": ["swg", "ui_select_popup.wav", -2.0],      # an NPC's wares: vendor, quartermaster, trainer, player stall
	&"npc": ["swg", "int_select.wav", -2.0],            # talking to someone (no window of theirs)
	&"container": ["swg", "ui_open_bckpck_container.wav", -3.0],   # inventory, a corpse, a box
	&"container_close": ["swg", "ui_close_bckpck_container.wav", -3.0],
	# Notices (Galaxies).
	&"feed": ["swg", "ui_incoming_im.wav", -6.0],       # a notice on the left rail
	&"notice": ["swg", "ui_objective_reached.wav", -3.0],   # the headline in the middle (a battle's outcome)
	&"level_up": ["swg", "skill_qualify.wav", -4.0],    # the level-up banner
	&"comm": ["swg", ["sys_comm_generic_01.wav", "sys_comm_generic_02.wav", "sys_comm_generic_03.wav",
			"sys_comm_generic_04.wav", "sys_comm_generic_05.wav"], -8.0],   # a comm message
	&"credits": ["swg", "item_vend.wav", -4.0],         # bought or sold something
	&"quest_accepted": ["swg", "ui_journal_updated.wav", -4.0],
	&"quest_complete": ["swg", "ui_objective_reached.wav", -2.0],
	&"quest_failed": ["swg", "ui_negative.wav", -4.0],
	# Abilities (Galaxies).
	&"refused": ["swg", "int_cannot_select.wav", -4.0],   # an ability key that can't fire (cooling down, no target...)
	&"ability_ready": ["swg", "ui_increment_small.wav", -6.0],   # a long cooldown over
}
# The menus' cues in the Galaxies UI skin (docs/GALAXIES_UI_SKIN.md):
# Galaxies' own, as its buttons (ui_styles.inc's MouseOverSound and
# ReleaseSound) and windows played them. The rest stay as CUES has them.
const GALAXIES_CUES := {
	&"hover": ["swg", "ui_rollover.wav", -4.0],
	&"click": ["swg", "ui_select_popup.wav", -4.0],
	&"select_unit": ["swg", "ui_button_confirm.wav", -4.0],
	&"open": ["swg", "ui_button_arrow_forward.wav", -4.0],
	&"close": ["swg", "ui_close_window.wav", -4.0],
	&"error": ["swg", "ui_negative.wav", -4.0],
}
# Cues of a screen opening: any of them silences a "close" in the same frame.
const OPENING := [&"open", &"terminal", &"shop", &"container"]

static var _audio: RefCounted = null  # the game's Bf2Audio
static var _pending: Array[StringName] = []
static var galaxies := false  # the Galaxies UI skin is on: GALAXIES_CUES (Settings.apply_ui_skin)


static func setup(audio: RefCounted) -> void:
	_audio = audio
	_pending.clear()


# `audio` is going (Bf2Audio.dispose): if it's ours, drop it and what was
# queued for it, so the frame's end plays nothing into its freed players.
static func forget(audio: RefCounted) -> void:
	if _audio == audio:
		_audio = null
		_pending.clear()


static func play(cue: StringName) -> void:
	if _audio == null or not CUES.has(cue) or _pending.has(cue):
		return
	if _pending.is_empty():
		_flush.call_deferred()
	_pending.append(cue)


# Which cue a notice from the server plays: what kind of notice it is, by how
# it starts; `fallback` for any other.
static func for_notice(msg: String, fallback: StringName) -> StringName:
	if msg.begins_with("Purchased ") or msg.begins_with("Sold ") or msg.begins_with("Bought "):
		return &"credits"
	if msg.begins_with("Quest accepted: "):
		return &"quest_accepted"
	if msg.begins_with("Quest complete: ") or msg.begins_with("Mission complete: "):
		return &"quest_complete"
	if msg.begins_with("Mission failed: "):
		return &"quest_failed"
	return fallback


static func _flush() -> void:
	var cues := _pending.duplicate()
	_pending.clear()
	if _audio == null:
		return
	var opening := false
	for cue: StringName in cues:
		opening = opening or OPENING.has(cue)
	for cue: StringName in cues:
		if cue == &"close" and opening:
			continue
		var spec: Array = GALAXIES_CUES[cue] if galaxies and GALAXIES_CUES.has(cue) else CUES[cue]
		if str(spec[0]) == "bf2":
			_audio.play_2d(str(spec[1]), db_to_linear(float(spec[2])))
		else:
			var files: Variant = spec[1]
			var file: String = str(files.pick_random()) if files is Array else str(files)
			_audio.play_file_2d(SWG_DIR + file, float(spec[2]))
