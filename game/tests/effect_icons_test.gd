# What buffs and debuffs do, on the HUD, and planet control on the maps
# (bug report 127; game/ui/effect_icons.gd, game/ui/ability_bar.gd,
# game/ui/galaxy_control.gd, game/ui/world_map_screen.gd):
# 1. Each stat change in words with what it touches: a slow is speed and bad,
#    a planet's buff good, a damage over time its type's; conditions by
#    flag, name or damage type; Galaxies' glyphs cut out where extracted.
# 2. Planet control's words: a holder, none, a planet found by a map title.
# 3. The effects column and the world map's Galaxy page, painted without
#    errors. Pass a path prefix as the first user argument to save
#    screenshots (<prefix>_effects.png, <prefix>_galaxy.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const EffectIcons = preload("res://ui/effect_icons.gd")
const GalaxyControl = preload("res://ui/galaxy_control.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")

var _bar: AbilityBar
var _map: WorldMapScreen
var _shot := ""
var _frames := 0

const CONTROL := [
	{"planet": "Tatooine", "side": 1, "buff": "Dune Racers", "detail": "+5% vehicle speed"},
	{"planet": "Naboo", "side": 2, "buff": "Gungan Shield Lore", "detail": "+5% shield capacity"},
	{"planet": "Corellia", "side": -1, "buff": "Corellian Munitions", "detail": "-10% ammo use"},
	{"planet": "Yavin 4", "side": 0, "buff": "Jungle Scouts", "detail": "Creatures and outlaws notice you 10% nearer"},
]
# A rest spot's and a field camp's reach, as the server sends them (admin
# requests 247 and 248).
const REST_SPOT := {"id": "structure_rest", "name": "Rest Spot", "flags": 1 << 10, "remaining": 268.0,
		"heal_per_second": 3.0}
const FIELD_CAMP := {"id": "structure_rest", "name": "Field Camp", "flags": 1 << 10, "remaining": 450.0,
		"heal_per_second": 6.0}


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))

	# 1. Words and icons.
	var chilled := {"id": "hit:chilled", "name": "Chilled", "flags": 1, "debuff": true,
			"modifiers": [{"stat": "run_speed", "add": 0.0, "multiply": 0.8}, {"stat": "sprint_factor", "add": 0.0, "multiply": 0.9}]}
	var parts := EffectIcons.describe(chilled)
	assert(parts.size() == 2, "chilled: %s" % [parts])
	assert(parts[0]["text"] == "-20% run speed" and parts[0]["icon"] == "speed" and not parts[0]["good"], "%s" % [parts[0]])
	assert(EffectIcons.status_icon(chilled) == "frozen")
	var dune := {"id": "planet:tatooine", "name": "Dune Racers (Tatooine)", "flags": 0,
			"modifiers": [{"stat": "vehicle_speed", "add": 0.0, "multiply": 1.05}]}
	parts = EffectIcons.describe(dune)
	assert(parts.size() == 1 and parts[0]["text"] == "+5% vehicle speed" and parts[0]["icon"] == "vehicle" and parts[0]["good"])
	assert(EffectIcons.status_icon(dune) == "" and EffectIcons.lead_icon(dune, parts) == "vehicle")
	var nym := EffectIcons.describe({"modifiers": [{"stat": "mitigation_explosive", "add": 0.03, "multiply": 1.0}]})
	assert(nym[0]["text"] == "3% less explosive damage" and nym[0]["good"], "%s" % [nym])
	var rori := EffectIcons.describe({"modifiers": [{"stat": "effect_resistance", "add": 0.05, "multiply": 1.0}]})
	assert(rori[0]["text"] == "debuffs on you 5% shorter", "%s" % [rori])
	# Corellian Munitions: an ammo saving, every tenth shot free (the owner, 2026-12-27).
	var munitions := EffectIcons.describe({"modifiers": [{"stat": "ammo_saving", "add": 0.1, "multiply": 1.0}]})
	assert(munitions[0]["text"] == "-10% ammo use" and munitions[0]["good"] and munitions[0]["icon"] == "weapon", "%s" % [munitions])
	var yavin := EffectIcons.describe({"modifiers": [{"stat": "notice", "add": 0.0, "multiply": 0.9}]})
	assert(yavin[0]["good"] and yavin[0]["icon"] == "stealth", "%s" % [yavin])
	var ion := EffectIcons.describe({"modifiers": [{"stat": "shield_recharge", "add": 0.0, "multiply": 0.0}]})
	assert(ion[0]["text"] == "no shield recharge" and not ion[0]["good"])
	var burning := {"id": "hit:burning", "name": "Burning", "flags": 1, "damage_per_second": 12.0, "damage_type": "laser"}
	parts = EffectIcons.describe(burning)
	assert(parts.size() == 1 and parts[0]["text"] == "12 burn damage/s" and parts[0]["icon"] == "burning")
	assert(EffectIcons.status_icon(burning) == "burning")
	# Red all over, damage over time with no modifiers (flagged or not).
	assert(EffectIcons.is_debuff(burning, parts))
	assert(EffectIcons.is_debuff({"name": "Bleeding", "damage_per_second": 4.0}, []))
	assert(EffectIcons.is_debuff({"name": "Stunned", "flags": 1}, []))
	assert(EffectIcons.is_debuff({"name": "Dazed", "debuff": true}, []))
	assert(not EffectIcons.is_debuff({"name": "Well Fed"}, []))
	assert(not EffectIcons.is_debuff(dune, EffectIcons.describe(dune)))
	assert(EffectIcons.is_debuff(chilled, EffectIcons.describe(chilled)))
	assert(EffectIcons.status_icon({"name": "Cloaked", "flags": 2}) == "cloaked")
	assert(EffectIcons.status_icon({"name": "Flashed", "flags": 256}) == "blinded")
	assert(EffectIcons.status_icon({"name": "Toxin", "damage_per_second": 3.0, "damage_type": "bio"}) == "poisoned")
	assert(EffectIcons.lead_icon({"debuff": true}, []) == "generic_down")
	# Admin requests 247 and 248: a rest spot's reach, shown while you stand in
	# it (core structure_rest_status: shown_only, flag 1 << 10, no condition's
	# icon): green, led by its heal, its words short enough for the strip.
	parts = EffectIcons.describe(REST_SPOT)
	assert(parts.size() == 1 and parts[0]["text"] == "heals 3/s" and parts[0]["icon"] == "heal" and parts[0]["good"],
			"rest spot: %s" % [parts])
	assert(not EffectIcons.is_debuff(REST_SPOT, parts))
	assert(EffectIcons.status_icon(REST_SPOT) == "" and EffectIcons.lead_icon(REST_SPOT, parts) == "heal")
	assert(EffectIcons.describe(FIELD_CAMP)[0]["text"] == "heals 6/s")
	if FileAccess.file_exists(EffectIcons.ATLAS):
		for key: String in EffectIcons.RECTS:
			var tex := EffectIcons.texture(key)
			assert(tex != null and tex.get_width() >= 23 and tex.get_width() <= 25, "icon %s" % key)
	else:
		print("effect_icons: ui_rebel_icons.dds not extracted: icons not checked")

	# 2. Planet control's words.
	assert(GalaxyControl.holder_text(CONTROL[0]) == "Held by the Empire: Dune Racers (+5% vehicle speed)")
	assert(GalaxyControl.holder_text(CONTROL[2]) == "Held by no one")
	assert(GalaxyControl.find(CONTROL, "Yavin4") == CONTROL[3])
	assert(GalaxyControl.of_title(CONTROL, "Mos Eisley, Tatooine") == CONTROL[0])
	assert(GalaxyControl.of_title(CONTROL, "Labor Outpost, Yavin4") == CONTROL[3])
	assert(GalaxyControl.buffed({"effects": [{"id": "planet:yavin 4"}, {"id": "meal"}]}) == ["yavin4"])

	# 3. Painted.
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	_bar = AbilityBar.new(art)
	_bar.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_bar)
	dune["remaining"] = 1e7
	chilled["remaining"] = 1.6
	burning["remaining"] = 2.4
	_bar.effects = [dune, chilled, burning, {"name": "Well Fed", "id": "meal", "remaining": 900.0,
			"modifiers": [{"stat": "max_health", "add": 50.0, "multiply": 1.0}, {"stat": "energy_restore", "add": 0.0, "multiply": 1.1}]},
			REST_SPOT.duplicate()]
	_bar.slots = [{"key": "1", "id": "doc_heal_dart", "name": "Heal Dart", "cooldown": 0.0, "total": 1.0}]
	_map = WorldMapScreen.new(art)
	_map.set_anchors_preset(Control.PRESET_FULL_RECT)
	_map.title = "Mos Eisley, Tatooine"
	_map.planet_control = CONTROL
	_map.planet_buffed = ["tatooine"]
	_map.own_side = 1
	_map.player_position = Vector3.ZERO
	_map._galaxy = true
	_map.visible = false
	root.add_child(_map)


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 5:
		_bar.queue_redraw()
	if _frames == 20 and _shot != "":
		root.get_texture().get_image().save_png("%s_effects.png" % _shot)
	if _frames == 21:
		_bar.visible = false
		_map.open_map()
	if _frames == 24:
		_map.queue_redraw()
	if _frames < 40:
		return false
	if _shot != "":
		root.get_texture().get_image().save_png("%s_galaxy.png" % _shot)
	print("effect_icons: all passed")
	quit(0)
	return true
