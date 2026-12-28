# What a buff or debuff does, for the HUD (bug report 127: the HUD listed
# them by name only). Each change an effect makes (its stat modifiers, a heal
# or damage over time) is put in words ("+5% vehicle speed", "-20% run
# speed", "12 damage/s") under an icon for what it touches (health, stamina,
# speed, armor, shields...), and the effect itself gets an icon for the
# condition it is where it's one (burning, poisoned, frozen, snared, stunned,
# blinded, marked, cloaked...). The icons are Galaxies' own white state and
# buff glyphs (texture/ui_rebel_icons.dds, extracted by game/ui/swg_ui_files.txt;
# their SourceRects from ui/ui_styles.inc's /Styles.Icon names), tinted green
# for good and red for bad, as Galaxies tinted them.
#
#   var parts := EffectIcons.describe(effect)   # [{icon, text, good}], effect as SpecialistUI lists it
#   var icon := EffectIcons.status_icon(effect) # the condition's icon key ("" none: use parts[0]'s)
#   var tex := EffectIcons.texture(icon)        # null while the atlas isn't extracted
extends RefCounted

const ATLAS := "res://imported_assets/ui/swg/ui_rebel_icons.dds"

# Icon keys -> SourceRect (left, top, right, bottom) in ui_rebel_icons, with
# the /Styles.Icon style each is.
const RECTS := {
	"health": [486, 254, 510, 278],        # buffs.healthBuff
	"health_down": [463, 372, 487, 396],   # buffs.healthDebuff
	"heal": [462, 140, 486, 164],          # command_old.quickHeal
	"stamina": [462, 347, 486, 371],       # buffs.actionBuff
	"stamina_down": [416, 393, 440, 417],  # buffs.actionDebuff
	"speed": [324, 324, 348, 348],         # jedi.forceRun1
	"armor": [232, 163, 256, 187],         # social.defend
	"shield": [187, 211, 210, 235],        # jedi.forceShield1
	"resist": [348, 256, 372, 280],        # jedi.healStatesSelf
	"cooldown": [278, 140, 302, 164],      # social.wait
	"weapon": [209, 301, 233, 325],        # command_old.reload
	"stealth": [186, 301, 210, 325],       # posture.sneaking
	"progress": [462, 231, 486, 255],      # buffs.musicBuff
	"vehicle": [255, 347, 279, 371],       # state.driving
	"force": [4, 370, 28, 394],            # jedi.channelForce
	"generic": [415, 301, 439, 325],       # buffs.mindBuff
	"generic_down": [486, 300, 510, 324],  # buffs.mindDebuff
	# Conditions:
	"burning": [416, 70, 440, 94],         # buffs.fire
	"poisoned": [416, 162, 440, 186],      # buffs.poison
	"bleeding": [439, 92, 463, 116],       # buffs.bleed
	"diseased": [415, 117, 439, 141],      # buffs.disease
	"frozen": [163, 209, 187, 233],        # state.frozen
	"snared": [209, 209, 233, 233],        # state.immobilized
	"dizzy": [94, 209, 118, 233],          # state.dizzy
	"stunned": [232, 140, 256, 164],       # state.stunned
	"blinded": [71, 209, 95, 233],         # state.blinded
	"marked": [232, 186, 256, 210],        # state.tef
	"intimidated": [232, 209, 256, 233],   # state.intimidated
	"cloaked": [186, 301, 210, 325],       # posture.sneaking
	"fed": [438, 323, 462, 347],           # buffs.foodStatMod
	"inspired": [462, 231, 486, 255],      # buffs.musicBuff
}

# A stat (loadout.h's Stat, by its data name): [what it touches (an icon
# key), what it's called, whether more is better, how a change shows:
# "pct" a multiplier as a percentage, "share" an added share (0.05: 5%),
# "less" an added share of damage taken away, "shorter" effect_resistance's].
const STATS := {
	"max_health": ["health", "health", true, "pct"],
	"healing_received": ["heal", "healing received", true, "pct"],
	"heal_given": ["heal", "healing done", true, "pct"],
	"run_speed": ["speed", "run speed", true, "pct"],
	"strafe_speed": ["speed", "strafe speed", true, "pct"],
	"sprint_factor": ["speed", "sprint speed", true, "pct"],
	"sprint_strafe": ["speed", "sprint strafe speed", true, "pct"],
	"jump_height": ["speed", "jump height", true, "pct"],
	"acceleration": ["speed", "acceleration", true, "pct"],
	"slide_time": ["speed", "slide time", true, "pct"],
	"roll_chain": ["speed", "rolls in a row", true, "pct"],
	"charge": ["speed", "shoulder charge", true, "pct"],
	"max_energy": ["stamina", "stamina", true, "pct"],
	"energy_restore": ["stamina", "stamina recovery", true, "pct"],
	"energy_restore_idle": ["stamina", "stamina recovery at rest", true, "pct"],
	"energy_drain_sprint": ["stamina", "sprint stamina cost", false, "pct"],
	"roll_cost": ["stamina", "roll stamina cost", false, "pct"],
	"mitigation": ["armor", "", true, "less"],
	"mitigation_ballistic": ["armor", "ballistic", true, "less"],
	"mitigation_laser": ["armor", "laser", true, "less"],
	"mitigation_electro": ["armor", "electric", true, "less"],
	"mitigation_bio": ["armor", "bio", true, "less"],
	"mitigation_explosive": ["armor", "explosive", true, "less"],
	"mitigation_melee": ["armor", "melee", true, "less"],
	"damage_taken": ["armor", "damage taken", false, "pct"],
	"shield_capacity": ["shield", "shield capacity", true, "pct"],
	"shield_recharge": ["shield", "shield recharge", true, "pct"],
	"shield_delay": ["shield", "shield recharge delay", false, "pct"],
	"blast_shield": ["shield", "of blast damage refills shields", true, "share"],
	"shield_overcharge": ["shield", "shield overcharge", true, "share"],
	"effect_resistance": ["resist", "", true, "shorter"],
	"stagger_resist": ["resist", "stagger resistance", true, "share"],
	"slow_resist": ["resist", "slow resistance", true, "share"],
	"explosion_push_resist": ["resist", "blast knockback resistance", true, "share"],
	"ability_cooldown": ["cooldown", "ability cooldowns", false, "pct"],
	"doctor_cooldown": ["cooldown", "Doctor cooldowns", false, "pct"],
	"ammo_saving": ["weapon", "ammo use", true, "saving"],
	"self_blast": ["weapon", "damage from your own blasts", false, "pct"],
	"notice": ["stealth", "distance creatures notice you from", false, "pct"],
	"radar_quiet": ["stealth", "hidden from radar when firing", true, "flag"],
	"xp_gain": ["progress", "experience", true, "pct"],
	"faction_gain": ["progress", "Faction Points", true, "pct"],
	"vehicle_speed": ["vehicle", "vehicle speed", true, "pct"],
	"vehicle_boost_drain": ["vehicle", "boost energy use", false, "pct"],
	"max_force": ["force", "Force pool", true, "pct"],
	"force_regen": ["force", "Force regeneration", true, "pct"],
	"force_power": ["force", "Force power", true, "pct"],
}

# Effect flags (specialist.h effect_flag) that are conditions.
const FLAG_DEBUFF := 1
const FLAG_ICONS := [[1 << 8, "blinded"], [1 << 1, "cloaked"], [1 << 6, "marked"], [1 << 3, "inspired"],
		[1 << 4, "vehicle"], [1 << 9, "vehicle"]]
# Words in an effect's id or name that make it a condition (lowercase).
const WORD_ICONS := [["burn", "burning"], ["poison", "poisoned"], ["toxin", "poisoned"],
		["bleed", "bleeding"], ["disease", "diseased"], ["chill", "frozen"], ["frozen", "frozen"],
		["cryo", "frozen"], ["snare", "snared"], ["tangle", "snared"], ["bola", "snared"],
		["daze", "dizzy"], ["dizzy", "dizzy"], ["stun", "stunned"], ["ioniz", "stunned"], ["knock", "stunned"],
		["blind", "blinded"], ["intimidat", "intimidated"], ["suppress", "intimidated"],
		["fear", "intimidated"], ["cloak", "cloaked"], ["meal", "fed"], ["well fed", "fed"],
		["inspir", "inspired"]]
# A damage over time's condition, by its damage type, when its name says none.
const DOT_ICONS := {"laser": "burning", "explosive": "burning", "bio": "poisoned", "ballistic": "bleeding",
		"electro": "stunned", "melee": "bleeding"}
const DAMAGE_NAMES := {"laser": "burn", "explosive": "burn", "bio": "poison", "ballistic": "bleed",
		"electro": "shock", "melee": "bleed"}

static var _atlas_image: Image
static var _atlas_tried := false
static var _cache := {}


# The changes `effect` makes, in words, each with what it touches:
# [{icon, text, good}]. `effect`: {modifiers: [{stat, add, multiply}],
# heal_per_second, damage_per_second, damage_type, debuff}.
static func describe(effect: Dictionary) -> Array:
	var out: Array = []
	for m: Dictionary in effect.get("modifiers", []):
		var part := _modifier(str(m.get("stat", "")), float(m.get("add", 0.0)), float(m.get("multiply", 1.0)))
		if not part.is_empty():
			out.append(part)
	var heal := float(effect.get("heal_per_second", 0.0))
	if heal > 0.0:
		out.append({"icon": "heal", "text": "heals %s/s" % _number(heal), "good": true})
	var dot := float(effect.get("damage_per_second", 0.0))
	if dot > 0.0:
		var type := str(effect.get("damage_type", ""))
		out.append({"icon": DOT_ICONS.get(type, "health_down"),
				"text": "%s %s damage/s" % [_number(dot), DAMAGE_NAMES.get(type, type)], "good": false})
	return out


# One stat change in words, {} if it changes nothing.
static func _modifier(stat: String, add: float, multiply: float) -> Dictionary:
	if is_equal_approx(add, 0.0) and is_equal_approx(multiply, 1.0):
		return {}
	var spec: Array = STATS.get(stat, ["generic", stat.replace("_", " "), true, "pct"])
	var icon := str(spec[0])
	var label := str(spec[1])
	var more_good := bool(spec[2])
	var style := str(spec[3])
	var up := add > 0.0 if not is_equal_approx(add, 0.0) else multiply > 1.0
	var good := up == more_good
	var words := ""
	if style == "flag":
		words = label if up else "no longer " + label
	elif style == "less":
		var share := add if not is_equal_approx(add, 0.0) else multiply - 1.0
		var kind := (label + " ") if label != "" else ""
		words = "%s%% %s %sdamage" % [_number(absf(share) * 100.0), "less" if share > 0.0 else "more", kind]
	elif style == "saving":
		# An ammo saving (+0.1): "-10% ammo use", every tenth shot free.
		words = "%s%s%% %s" % ["-" if add > 0.0 else "+", _number(absf(add) * 100.0), label]
	elif style == "shorter":
		var share := add if not is_equal_approx(add, 0.0) else multiply - 1.0
		words = "debuffs on you %s%% %s" % [_number(absf(share) * 100.0), "shorter" if share > 0.0 else "longer"]
	elif style == "share" and not is_equal_approx(add, 0.0):
		words = "%+d%% %s" % [roundi(add * 100.0), label]
	elif not is_equal_approx(multiply, 1.0):
		words = ("no " + label) if multiply <= 0.0 else "%+d%% %s" % [roundi((multiply - 1.0) * 100.0), label]
		if not is_equal_approx(add, 0.0):
			words += ", %s%s" % ["+" if add > 0.0 else "", _number(add)]
	else:
		words = "%s%s %s" % ["+" if add > 0.0 else "", _number(add), label]
	if not good and (icon == "health" or icon == "stamina" or icon == "generic"):
		icon += "_down"
	return {"icon": icon, "text": words, "good": good}


static func _number(value: float) -> String:
	return "%d" % roundi(value) if absf(value - roundf(value)) < 0.05 else "%.1f" % value


# The condition `effect` is, if it's one (its flags, its id and name, a
# damage over time's type): an icon key, "" for none.
static func status_icon(effect: Dictionary) -> String:
	var flags := int(effect.get("flags", 0))
	for f: Array in FLAG_ICONS:
		if flags & int(f[0]):
			return str(f[1])
	var words := (str(effect.get("id", "")) + " " + str(effect.get("name", ""))).to_lower()
	for w: Array in WORD_ICONS:
		if words.contains(str(w[0])):
			return str(w[1])
	if float(effect.get("damage_per_second", 0.0)) > 0.0:
		return str(DOT_ICONS.get(str(effect.get("damage_type", "")), "health_down"))
	return ""


# The icon the HUD leads an effect with: its condition's, else what its first
# change touches, else a plain buff or debuff.
static func lead_icon(effect: Dictionary, parts: Array) -> String:
	var status := status_icon(effect)
	if status != "":
		return status
	if not parts.is_empty():
		return str(parts[0]["icon"])
	return "generic_down" if is_debuff(effect, parts) else "generic"


# Whether the HUD shows an effect as a debuff (red): flagged one (its
# "debuff", or flags' bit 1), damage over time (burning, poisoned,
# bleeding...: a hit's needn't be flagged), or every change it makes bad.
static func is_debuff(effect: Dictionary, parts: Array = []) -> bool:
	if bool(effect.get("debuff", false)) or (int(effect.get("flags", 0)) & 1) != 0:
		return true
	if float(effect.get("damage_per_second", 0.0)) > 0.0:
		return true
	if parts.is_empty():
		return false
	for p: Dictionary in parts:
		if bool(p.get("good", true)):
			return false
	return true


# An icon's texture (white, to tint), or null where Galaxies' atlas isn't
# extracted (the words still say it all).
static func texture(key: String) -> Texture2D:
	if _cache.has(key):
		return _cache[key]
	var tex: Texture2D = null
	var image := _atlas()
	if image != null and RECTS.has(key):
		var r: Array = RECTS[key]
		var part := image.get_region(Rect2i(int(r[0]), int(r[1]), int(r[2]) - int(r[0]), int(r[3]) - int(r[1])))
		part.convert(Image.FORMAT_RGBA8)
		part.generate_mipmaps()
		tex = ImageTexture.create_from_image(part)
	_cache[key] = tex
	return tex


static func _atlas() -> Image:
	if _atlas_tried:
		return _atlas_image
	_atlas_tried = true
	if not FileAccess.file_exists(ATLAS):
		return null
	var image := Image.new()
	if image.load_dds_from_buffer(FileAccess.get_file_as_bytes(ATLAS)) != OK or image.is_empty():
		return null
	if image.is_compressed():
		image.decompress()
	_atlas_image = image
	return image
