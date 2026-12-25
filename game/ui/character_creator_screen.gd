# Character Creator screen, in two steps. 1, Appearance: species & gender
# picker, body & face blend-shape sliders, palette swatches, hair styles,
# markings, species traits, randomizer and name generator. 2, Starting Gear:
# the primary weapon, armor and sidearm a new character starts with (core
# starter_primaries, starter_armors, starter_sidearms), sent with the
# appearance as its "starter" and nothing more: none of it is for good, and
# the screen says so. The stage wears what's picked (CharacterLooks
# starter_look, as the world dresses it), plain clothes or nothing, and turns
# as it's dragged.
extends "res://ui/bf2_screen.gd"

signal character_created(record: Dictionary)
signal closed

const CharacterStage = preload("res://rendering/character_stage.gd")
const CharacterLooks = preload("res://ui/character_looks.gd")

const TABS := ["Body", "Face", "Colors", "Hair", "Traits"]
const STEPS := ["Appearance", "Starting Gear"]
# What the stage wears: the starting gear picked, the plain clothes under it,
# or nothing.
const OUTFITS := ["gear", "clothes", "none"]
const OUTFIT_LABELS := {"gear": "Outfit: Starting Gear", "clothes": "Outfit: Clothes", "none": "Outfit: None"}
# The starting gear a new character's offered first: a middling kit.
const DEFAULT_CHOICE := {"primary": "carbine", "armor": "medium", "sidearm": "pistol"}
# What each starting choice is like, under its name.
const ROLES := {
	"carbine": "An all-round blaster for middle range.",
	"rifle": "Steady and accurate at longer range.",
	"scattergun": "Devastating up close, weak further off.",
	"sniper": "Picks foes off from far away, a shot at a time.",
	"launcher": "Rockets that home on vehicles; slow to reload.",
	"melee": "A two-handed lance, for fighting up close.",
	"unarmored": "The quickest feet and the most stamina, and +%d credits to spend instead.",
	"light": "Some protection, and quick on your feet.",
	"medium": "Balanced protection and pace.",
	"heavy": "The most protection, at a slower pace.",
	"pistol": "A quick blaster to draw when your primary's busy.",
	"vibroblade": "A one-handed blade for close quarters.",
}
const NOTICE := "This only picks the gear you start with. None of it is permanent: any character can use any " \
		+ "weapon or armor, and you'll find, buy and craft more as you play."
const RING := Color(0.35, 0.65, 1.0)  # (the plinth's, character_preview.gd)
const CharacterPreview = preload("res://ui/character_preview.gd")  # (the plinth's size)
const FACE_PITCH := 4.0  # degrees the menu's camera looks down at the head (stage_camera)
const BODY_PITCH := 6.0  # ... and at the whole body on its plinth

const NAME_PREFIXES := {
	"human": ["Jarek", "Kael", "Mira", "Tarin", "Vex", "Sera", "Corin", "Dax"],
	"twilek": ["Aayla", "Bib", "Oola", "Nym", "Lyn", "Koa", "Rianna", "Vette"],
	"zabrak": ["Bao", "Darth", "Koth", "Maris", "Sugi", "Tiro", "Zeth", "Kaelen"],
	"rodian": ["Greedo", "Navik", "Wald", "Neela", "Doda", "Onaconda", "Thuku", "Zev"],
	"bothan": ["Borsk", "Koth", "Tereb", "Fey'lya", "Myn", "Nola", "Asyr", "Kair"],
	"sullustan": ["Nien", "Ten", "Syub", "Dllr", "Sian", "Jae", "Kerl", "Aril"],
	"moncal": ["Ackbar", "Raddus", "Gial", "Lee-Char", "Ibtisam", "Naut", "Bant", "Cilghal"],
	"trandoshan": ["Bossk", "Cradossk", "Qyz", "Ssk", "Tosk", "Vossk", "Zir", "Krassk"],
	"wookiee": ["Chewbacca", "Lowbacca", "Zaalbar", "Hanharr", "Tarfful", "Gungi", "Attichitcuk", "Lumpa"],
	"ithorian": ["Momaw", "Chodo", "Roron", "Bulduga", "Ooroo", "Tendau", "Zon", "Voro"],
}
const NAME_SUFFIXES := ["", " Vao", " Dur", " Kryze", " Nunb", " Nadon", " Fett", " Ordo", " Vos", " Solo"]

var _store: Object
var _stage: CharacterStage
var _species_list: Array = []
var _species_idx := 0
var _gender := "male"
var _tab := 0
var _face_page := 0
var _color_page := 0

var _sliders: Dictionary = {}        # customization name -> float (0..1)
var _colors: Dictionary = {}         # variable -> int palette index
var _color_vars: Array = []          # [{variable, label, palette, count}]
var _discrete_vars: Array = []       # [{name, variable, max_count}]
var _hairs: Array = []
var _hair_idx := -1                  # -1 = bald
var _allow_bald := true
var _char_name := ""
var _error_msg := ""
var _camera_face := false
var _stage_rect := Rect2()           # stage_rect's, as last painted
# A Game Master character (docs/GM.md), offered to an admin account only (the
# menu sets gm_allowed; the server decides): it can't die, buys from NPC
# vendors for nothing and wears a GM mark. Kept apart from normal characters.
var gm_allowed := false
var _gm := false
var _turntable_dragging := false
var _phase := 0                      # STEPS: 0 appearance, 1 starting gear
var _outfit := "gear"                # OUTFITS: what the stage wears
var _choice: Dictionary = {}         # the starting gear picked: {primary, armor, sidearm} option ids
var _held := "primary"               # the weapon in hand on the stage: the last one picked
var _worn_key := ""                  # what the stage last put on (not again for the same)
var _clothes: Dictionary = {}        # item id -> model path ("{g}" for the gender)
var _defs: Dictionary = {}           # item id -> catalog entry (names of the starting gear)

# What a new character starts in (core: starter_clothes): the slot each covers.
const PLAIN_CLOTHES := {"cloth_shirt_tunic": "chest", "cloth_pants_cargo": "leggings", "cloth_boots_leather": "boots"}
# A Wookiee's and an Ithorian's own instead: cut for their bodies, they show
# where the rest doesn't.
const SPECIES_CLOTHES := {
	"wookiee": {"cloth_shirt_wke_s01": "chest", "cloth_skirt_wke_s01": "leggings"},
	"ithorian": {"cloth_shirt_ith_s01": "chest", "cloth_pants_ith_s01": "leggings"},
}
const SWATCH_LIMIT := 32             # palette entries offered (and randomized over)


func open(store: Object, stage: CharacterStage) -> void:
	_store = store
	_stage = stage
	_species_list = store.get_species_list() if store != null else []
	_species_idx = 0
	_gender = "male"
	_tab = 0
	_face_page = 0
	_char_name = _random_name()
	_error_msg = ""
	_camera_face = false
	_gm = false
	_phase = 0
	_outfit = "gear"
	_choice = DEFAULT_CHOICE.duplicate()
	_held = "primary"
	_load_clothes()
	_reload_species()
	visible = true
	grab_focus()
	queue_redraw()


func is_face_camera() -> bool:
	return _camera_face


# Where the stage shows (this screen's coordinates): the open middle between
# the side panels, under the top buttons and over the Name bar, as last
# painted; the whole screen before that.
func stage_rect() -> Rect2:
	return _stage_rect if _stage_rect.has_area() else Rect2(Vector2.ZERO, size)


# The menu's camera for the stage (main_menu.gd), seeing it through `fov`
# (vertical, degrees) on a screen this one's shape: {position, target,
# h_offset, v_offset}, or {} with nothing on the stage. View: Face frames the
# head as it stands now (CharacterStage.framing: after the species, Height and
# the idle stance) at half stage_rect's height; Full Body the head's top down
# to the plinth's foot; either in the middle of stage_rect, not of the screen.
func stage_camera(fov: float) -> Dictionary:
	if _stage == null:
		return {}
	var at := _stage.framing()
	if at.is_empty():
		return {}
	var head: Vector3 = at["head"]
	var top := float(at["top"])
	var points := PackedVector3Array()
	if _camera_face:
		var chin := float(at["chin"])
		var middle := Vector3(head.x, (top + chin) * 0.5, head.z)
		var half := Vector3(0.4, 0.5, 0.0) * (top - chin)  # (a head's about four fifths as wide as tall)
		for corner: Vector3 in [Vector3(-1, -1, 0), Vector3(1, -1, 0), Vector3(-1, 1, 0), Vector3(1, 1, 0)]:
			points.append(middle + half * corner)
		return frame_points(points, middle, FACE_PITCH, fov, size, stage_rect(), Vector2(0.6, 0.5))
	for i in 12:
		var a := TAU * i / 12.0
		var round_dir := Vector3(sin(a), 0.0, cos(a))
		points.append(round_dir * (CharacterPreview.PLINTH_RADIUS + 0.08) + Vector3.DOWN * CharacterPreview.PLINTH_TOP)
		points.append(round_dir * CharacterPreview.PLINTH_RADIUS)
	for side in [-0.25, 0.25]:
		points.append(Vector3(head.x + side, top + 0.05, head.z))
	return frame_points(points, Vector3(0.0, (top - CharacterPreview.PLINTH_TOP) * 0.5, 0.0), BODY_PITCH, fov, size,
			stage_rect(), Vector2(0.92, 0.94))


# A camera looking at `center` from in front (+z), `pitch_deg` down, far
# enough back that `points` take up `fill` of `free` (a rect of a `view`-sized
# screen) across and down at most, and offset (Camera3D h_offset, v_offset:
# the view slid, not turned) so they're in its middle. `fov`: vertical,
# degrees (KEEP_HEIGHT, Camera3D's default). Returns {position, target,
# h_offset, v_offset}.
static func frame_points(points: PackedVector3Array, center: Vector3, pitch_deg: float, fov: float, view: Vector2,
		free: Rect2, fill: Vector2) -> Dictionary:
	var tall := maxf(1.0, view.y)
	var k := 0.5 / tan(deg_to_rad(fov * 0.5))  # screen heights per unit across, a unit away
	var room := Rect2(free.position / tall, free.size / tall)  # (in screen heights)
	var back := Vector3(0.0, sin(deg_to_rad(pitch_deg)), cos(deg_to_rad(pitch_deg)))
	var look := Basis.looking_at(-back, Vector3.UP)
	var to_camera := look.inverse()
	var distance := 3.0
	var lo := Vector2.ZERO
	var hi := Vector2.ZERO
	for pass_n in 8:
		var eye := center + back * distance
		lo = Vector2(INF, INF)
		hi = -lo
		for p in points:
			var c := to_camera * (p - eye)
			var on := Vector2(c.x, -c.y) / maxf(0.05, -c.z) * k  # screen heights from its middle, y down
			lo = lo.min(on)
			hi = hi.max(on)
		if pass_n == 7:
			break
		# (Their spread goes about as one over the distance.)
		distance = maxf(0.3, distance * maxf((hi.x - lo.x) / maxf(1e-4, room.size.x * fill.x),
				(hi.y - lo.y) / maxf(1e-4, room.size.y * fill.y)))
	var shift := room.get_center() - Vector2(view.x / tall * 0.5, 0.5) - (lo + hi) * 0.5
	return {"position": center + back * distance, "target": center,
			"h_offset": -shift.x * distance / k, "v_offset": shift.y * distance / k}


func _load_clothes() -> void:
	_clothes.clear()
	_defs.clear()
	if _store == null:
		return
	var catalog: Array = _store.get_catalog()
	if catalog.is_empty() and _store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK:
		catalog = _store.get_catalog()
	for def: Dictionary in catalog:
		var id := str(def.get("id", ""))
		_defs[id] = def
		var starter := PLAIN_CLOTHES.has(id)
		for sp: String in SPECIES_CLOTHES:
			starter = starter or (SPECIES_CLOTHES[sp] as Dictionary).has(id)
		if starter and str(def.get("model", "")) != "":
			_clothes[id] = str(def["model"])


# The clothes this species starts in, as shown (none in a slot it doesn't
# show, but its own clothes anywhere).
func _wearable_clothes() -> Array:
	var sp := str(_current_species().get("id", ""))
	var own := SPECIES_CLOTHES.has(sp)
	var worn: Dictionary = SPECIES_CLOTHES[sp] if own else PLAIN_CLOTHES
	var hidden: PackedStringArray = _current_species().get("hidden_slots", PackedStringArray())
	var g := "f" if _gender == "female" else "m"
	var out: Array = []
	for id: String in worn:
		if _clothes.has(id) and (own or not hidden.has(str(worn[id]))):
			out.append(str(_clothes[id]).replace("{g}", g))
	return out


# The helmet's off while the face is made (it hides the face and the hair).
func _hide_helmet() -> bool:
	return _camera_face or (_phase == 0 and _tab in [1, 2, 3])


# The stage in the outfit chosen: the starting gear (as the world dresses a
# new character in it, holding the weapon last picked), the plain clothes or
# nothing. Nothing done when it's in that already.
func _apply_outfit() -> void:
	if _stage == null:
		return
	var worn: Array = []
	var weapon := ""
	var anim_set := "rifle"
	if _outfit == "gear":
		var look := CharacterLooks.starter_look(_store, str(_current_species().get("id", "human")), _gender,
				_choice, _held, _hide_helmet())
		if look.is_empty():
			worn = _wearable_clothes()
		else:
			worn = Array(str(look["worn"]).split(",", false))
			if not _camera_face:  # (no gun across the face)
				weapon = str(look["weapon"])
				anim_set = str(look["anim_set"])
	elif _outfit == "clothes":
		worn = _wearable_clothes()
	var bare := _hide_helmet()  # (and what else is worn on the head: a Wookiee's chest plate's helmet)
	var key := "|".join([",".join(PackedStringArray(worn)), weapon, anim_set, str(bare)])
	if key == _worn_key:
		return
	_worn_key = key
	_stage.set_worn_models(worn, weapon, anim_set, bare)
	_apply_to_stage()  # (the body's shape on what's put on)


func _current_species() -> Dictionary:
	return _species_list[_species_idx] if _species_idx >= 0 and _species_idx < _species_list.size() else {}


func _reload_species() -> void:
	var sp := _current_species()
	if sp.is_empty() or _stage == null:
		return
	var meta := _stage.load_species(str(sp["id"]), _gender)
	_allow_bald = bool(meta.get("allow_bald", true))
	_hairs = meta.get("hairs", [])
	_hair_idx = -1 if _allow_bald or _hairs.is_empty() else 0
	_worn_key = ""  # (a new body wears nothing yet)
	_sliders.clear()
	_sliders["height"] = 0.5
	_colors.clear()
	_color_vars.clear()
	_discrete_vars.clear()

	# Collect sliders and discrete variables from species.json customizations.
	var seen_sliders := {}
	var seen_disc := {}
	for c: Dictionary in meta.get("customizations", []):
		var cname := str(c.get("name", ""))
		var ctype := str(c.get("type", ""))
		var vars_str := str(c.get("variables", ""))
		if ctype == "hslider":
			if bool(c.get("discrete", false)) or vars_str.begins_with("index_"):
				if not seen_disc.has(vars_str) and vars_str != "":
					seen_disc[vars_str] = true
					var shown := cname.replace("_", " ").capitalize()
					if str(c.get("group", "")) == "lekku":
						shown = "Lekku " + shown
					_discrete_vars.append({"name": shown, "variable": vars_str})
			elif not seen_sliders.has(cname):
				seen_sliders[cname] = true
				_sliders[cname] = 0.5 if "," in vars_str or bool(c.get("is_scale", false)) else 0.0

	# Collect color variables from .colors.json materials.
	var seen_cvars := {}
	var materials: Dictionary = _stage.colors_data.get("materials", {})
	var palettes: Dictionary = _stage.colors_data.get("palettes", {})
	for mat_name: String in materials:
		var mat: Dictionary = materials[mat_name]
		for key: String in ["MAIN", "HUEB"]:
			var factor: Variant = mat.get(key)
			if factor is Dictionary:
				_register_color_var(factor, palettes, seen_cvars)
		for layer: Dictionary in mat.get("layers", []):
			if layer.get("color") is Dictionary:
				_register_color_var(layer["color"], palettes, seen_cvars)

	if _hair_idx >= 0:
		_stage.set_hair(str(_hairs[_hair_idx]["gltf"]), _colors)
		_register_hair_colors(seen_cvars)
	else:
		_stage.set_hair("", _colors)
	_order_color_vars()
	for d: Dictionary in _discrete_vars:
		d["max_count"] = _choice_count(str(d["variable"]))
	_discrete_vars = _discrete_vars.filter(func(d: Dictionary) -> bool: return int(d["max_count"]) > 1)
	_apply_outfit()
	_apply_to_stage()


# How many choices a numbered variable (index_age, index_texture_1) has: the
# most files a texture swap of it picks among, or styles a face layer of it.
func _choice_count(variable: String) -> int:
	var most := 0
	for data: Dictionary in [_stage.colors_data, _stage.hair_colors_data]:
		var materials: Dictionary = data.get("materials", {})
		for mat_name: String in materials:
			var entry: Dictionary = materials[mat_name]
			var swap: Variant = entry.get("swap")
			if swap is Dictionary and str((swap as Dictionary).get("variable", "")) == variable:
				most = maxi(most, ((swap as Dictionary).get("files", []) as Array).size())
			for layer: Dictionary in entry.get("layers", []):
				if str(layer.get("style", "")) == variable:
					most = maxi(most, (layer.get("textures", []) as Array).size())
	return most


# The colours in the order the species' customizations list them (skin,
# markings, eyes...), named for them, and the hair style's; where they list
# any, not what they don't (an eye's white: no one chose it in Galaxies).
func _order_color_vars() -> void:
	var rank := {}
	var names := {}
	var lekku := {}
	for c: Dictionary in _stage.species_meta.get("customizations", []):
		if str(c.get("type", "")) != "color":
			continue
		var v := str(c.get("variables", ""))
		if not rank.has(v):
			rank[v] = rank.size()
			names[v] = str(c.get("name", "")).trim_prefix("color_").replace("_", " ").capitalize()
		if str(c.get("group", "")) == "lekku" and v != "index_color_skin":
			lekku[v] = true
	for i in _color_vars.size():
		var cv: Dictionary = _color_vars[i]
		var v := str(cv["variable"])
		if names.has(v):
			cv["label"] = "Lekku Pattern Color" if lekku.has(v) else str(names[v])
		cv["order"] = int(rank.get(v, 1000 + i))
	if not rank.is_empty():
		_color_vars = _color_vars.filter(func(cv: Dictionary) -> bool: return rank.has(str(cv["variable"])) or bool(cv["hair"]))
	_color_vars.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["order"]) < int(b["order"]))


func _register_hair_colors(seen_cvars: Dictionary) -> void:
	if _stage == null or _stage.hair_colors_data.is_empty():
		return
	var palettes: Dictionary = _stage.hair_colors_data.get("palettes", {})
	var mats: Dictionary = _stage.hair_colors_data.get("materials", {})
	for m: String in mats:
		for key: String in ["MAIN", "HUEB"]:
			var f: Variant = mats[m].get(key)
			if f is Dictionary:
				_register_color_var(f, palettes, seen_cvars, "Hair" if key == "MAIN" else "Hair Accent")


# `hair_label` names a hair style's colours (their variables are only numbered).
func _register_color_var(factor: Dictionary, palettes: Dictionary, seen: Dictionary, hair_label := "") -> void:
	var v := str(factor.get("variable", ""))
	if v == "" or seen.has(v):
		return
	var pal_name := str(factor.get("palette", ""))
	var pal: PackedByteArray = palettes.get(pal_name, PackedByteArray())
	var count := pal.size() / 3
	if count <= 1:
		return
	seen[v] = true
	_colors[v] = int(factor.get("index", 0))
	var label := v.trim_prefix("index_color_").replace("_", " ").capitalize()
	if hair_label != "": label = hair_label
	elif label == "1": label = "Fur / Skin"
	elif label == "2": label = "Eyes"
	elif label == "3": label = "Markings"
	_color_vars.append({"variable": v, "label": label, "palette": pal, "count": count, "hair": hair_label != ""})


func _apply_to_stage() -> void:
	if _stage == null:
		return
	var sp := _current_species()
	var blends := {}
	for c: Dictionary in _stage.species_meta.get("customizations", []):
		if str(c.get("type", "")) != "hslider" or bool(c.get("discrete", false)) or bool(c.get("is_scale", false)):
			continue
		var cname := str(c.get("name", ""))
		var vars_str := str(c.get("variables", ""))
		if vars_str == "" or vars_str.begins_with("index_"):
			continue
		var t := float(_sliders.get(cname, 0.0))
		if bool(c.get("reverse", false)):
			t = 1.0 - t
		var parts := vars_str.split(",", false)
		if parts.size() == 2:
			blends[parts[0]] = maxf(0.0, (0.5 - t) * 2.0)
			blends[parts[1]] = maxf(0.0, (t - 0.5) * 2.0)
		elif parts.size() == 1:
			blends[parts[0]] = t
	var appearance := {
		"height": float(_sliders.get("height", 0.5)),
		"blends": blends,
		"colors": _colors,
		"hair": str(_hairs[_hair_idx]["id"]) if _hair_idx >= 0 and _hair_idx < _hairs.size() else "",
	}
	var body_h := float(sp.get("female_height" if _gender == "female" else "male_height", 1.78))
	_stage.apply_appearance(appearance, float(sp.get("scale_min", 0.88)), float(sp.get("scale_max", 1.12)), body_h)


func _paint() -> void:
	var sp := _current_species()
	var main_label := "Create" if _phase == 1 else "Next: Starting Gear"
	var main_w := maxf(148.0, art.text_width("gamefont_small", main_label, 1.0) + 28.0)
	# The bottom bar's buttons from either end, with Game Master's, need 1032
	# units across (a 4:3 window is 800): narrower, the screen shrinks to fit.
	fit_width(1032 + (main_w - 148.0) - 2.0 * FIT_MARGIN)
	var left := Rect2(18 * u, 18 * u, 230 * u, 500 * u)
	var right := Rect2(size.x - 368 * u, 18 * u, 350 * u, 500 * u)

	# Top, between the panels: the two steps, then the camera and the outfit.
	var mid := (left.end.x + right.position.x) * 0.5
	for i in STEPS.size():
		button(Rect2(mid + (-175 + i * 180) * u, 18 * u, 170 * u, 32 * u), STEPS[i], "phase:%d" % i, i == _phase)
	button(Rect2(mid - 175 * u, 56 * u, 170 * u, 26 * u),
			"View: Face" if _camera_face else "View: Full Body", "cam_toggle", _camera_face)
	button(Rect2(mid + 5 * u, 56 * u, 170 * u, 26 * u), OUTFIT_LABELS[_outfit], "outfit", _outfit == "gear")
	text("gamefont_tiny", "Drag to turn", Vector2(mid, size.y - 98 * u), "Center", DIM)
	# The open middle the stage is framed in (stage_camera): between the panels,
	# from under the View button to over the bottom bar (size.y - 72 units).
	_stage_rect = Rect2(left.end.x + 10 * u, 92 * u, right.position.x - left.end.x - 20 * u, size.y - 172 * u)

	if _phase == 1:
		_paint_summary(left)
		_paint_gear(right)
	else:
		_paint_species(left)
		frame(right)
		for i in TABS.size():
			button(Rect2(right.position + Vector2(12 + i * 65, 16) * u, Vector2(61, 28) * u),
					TABS[i], "tab:%d" % i, i == _tab)
		var cx := right.position.x + 18 * u
		var cy := right.position.y + 58 * u
		match _tab:
			0: _paint_sliders(cx, cy, right.size.x - 36 * u, ["body"])
			1: _paint_sliders(cx, cy, right.size.x - 36 * u, ["face", "eyes_nose", "trunk", "ears_chin_mouth"])
			2: _paint_colors(cx, cy, right.size.x - 36 * u)
			3: _paint_hair(cx, cy, right.size.x - 36 * u)
			4: _paint_traits(cx, cy, right.size.x - 36 * u, sp)

	# Bottom bar: Name, Randomize, Next (or Create), Back
	var bar := Rect2(18 * u, size.y - 72 * u, size.x - 36 * u, 56 * u)
	frame(bar)
	text("gamefont_small", "Name:", bar.position + Vector2(16, 19) * u, "Left", ACCENT)
	var name_box := Rect2(bar.position + Vector2(76, 12) * u, Vector2(210, 32) * u)
	draw_rect(name_box, ui(Color(0.02, 0.04, 0.08, 0.95)))
	draw_rect(name_box, ui(ACCENT), false, maxf(1.0, u))
	text("gamefont_small", _char_name + "_", name_box.position + Vector2(8, 7) * u, "Left", TEXT)
	button(Rect2(bar.position + Vector2(296, 12) * u, Vector2(124, 32) * u), "Random Name", "rand_name")
	button(Rect2(bar.position + Vector2(430, 12) * u, Vector2(116, 32) * u), "Randomize", "rand_look")
	var msg_x := 560.0
	if gm_allowed:
		button(Rect2(bar.position + Vector2(556, 12) * u, Vector2(150, 32) * u),
				"Game Master: On" if _gm else "Game Master: Off", "gm", _gm)
		msg_x = 716.0
	if _error_msg != "":
		text("gamefont_small", _error_msg, Vector2(bar.position.x + msg_x * u, bar.position.y + 19 * u),
				"Left", Color(1.0, 0.35, 0.3))
	elif _gm:
		text("gamefont_tiny", "Can't die, buys from vendors for free, marked GM",
				Vector2(bar.position.x + msg_x * u, bar.position.y + 21 * u), "Left", ACCENT)
	button(Rect2(Vector2(bar.end.x - (132 + main_w) * u, bar.position.y + 12 * u), Vector2(main_w, 32) * u),
			main_label, "create" if _phase == 1 else "phase:1")
	button(Rect2(Vector2(bar.end.x - 122 * u, bar.position.y + 12 * u), Vector2(106, 32) * u),
			art.localize("common.back"), "back")


# Step 1's left panel: species and gender.
func _paint_species(left: Rect2) -> void:
	frame(left)
	text("gamefont_medium", "Species", left.position + Vector2(18, 16) * u, "Left", ACCENT)
	for i in _species_list.size():
		var s: Dictionary = _species_list[i]
		button(Rect2(left.position + Vector2(18, 50 + i * 36) * u, Vector2(194, 30) * u),
				str(s["name"]), "sp:%d" % i, i == _species_idx)
	var gy := left.position.y + 426 * u
	text("gamefont_small", "Gender", Vector2(left.position.x + 18 * u, gy), "Left", ACCENT)
	button(Rect2(left.position.x + 18 * u, gy + 24 * u, 92 * u, 30 * u), "Male", "gender:male", _gender == "male")
	button(Rect2(left.position.x + 120 * u, gy + 24 * u, 92 * u, 30 * u), "Female", "gender:female", _gender == "female")


# Step 2's left panel: everything a new character starts with, the choices
# and what everyone gets (core ensure_starter_kit).
func _paint_summary(r: Rect2) -> void:
	frame(r)
	var x := r.position.x + 18 * u
	var w := r.size.x - 36 * u
	var y := r.position.y + 16 * u
	text("gamefont_medium", "You Start With", Vector2(x, y), "Left", ACCENT)
	y += 34 * u
	var opts := CharacterLooks.starter_options()
	var armor := CharacterLooks.find_option("armor", str(_choice.get("armor", "")))
	var bonus := int(opts.get("unarmored_credits", 0)) if (armor.get("pieces", []) as Array).is_empty() else 0
	var rows: Array = [
		["Primary Weapon", _option_item_name("primary")],
		["Sidearm", _option_item_name("sidearm")],
		["Armor", _armor_name(armor) if bonus == 0 else "None, just plain clothes"],
	]
	for id: String in opts.get("extras", PackedStringArray()):
		var def: Dictionary = _defs.get(id, {})
		rows.append(["Deflector Shield" if str(def.get("kind", "")) == "deflector_shield" else "Grenade",
				str(def.get("name", id))])
	rows.append(["Ammunition", "%s standard rounds" % _thousands(int(opts.get("ammo", 0)))])
	rows.append(["Credits", _thousands(int(opts.get("credits", 0)) + bonus)
			+ (" (+%s unarmored)" % _thousands(bonus) if bonus > 0 else "")])
	rows.append(["Faction Points", _thousands(int(opts.get("faction_points", 0)))])
	for row: Array in rows:
		text("gamefont_tiny", str(row[0]), Vector2(x, y), "Left", DIM)
		y += 14 * u
		y = wrapped_text("gamefont_small", str(row[1]), Vector2(x, y), w, TEXT) + 7 * u
	y += 6 * u
	wrapped_text("gamefont_tiny", "Change any of it whenever you like. Weapons and armor are bought, crafted and "
			+ "looted all over the galaxy, and anyone can use any of them.", Vector2(x, y), w, RING)


# Step 2's right panel: the notice, then the three choices.
func _paint_gear(r: Rect2) -> void:
	frame(r)
	var x := r.position.x + 18 * u
	var w := r.size.x - 36 * u
	var y := r.position.y + 16 * u
	var lines := wrap_lines("gamefont_small", NOTICE, w - 20 * u)
	var lh: float = art.line_height("gamefont_small", u) + 2.0 * u
	var box := Rect2(x, y, w, lines.size() * lh + 14 * u)
	draw_rect(box, ui(Color(0.08, 0.2, 0.36, 0.6)))
	draw_rect(box, ui(RING), false, maxf(1.0, u))
	var ly := y + 7 * u
	for l in lines:
		text("gamefont_small", l, Vector2(x + 10 * u, ly), "Left", TEXT)
		ly += lh
	y = box.end.y + 14 * u
	y = _paint_choice(x, y, w, "primary", "Primary Weapon", 2)
	y = _paint_choice(x, y, w, "armor", "Armor", 4)
	_paint_choice(x, y, w, "sidearm", "Sidearm", 2)


# One choice's buttons, `cols` across, and the one picked's name and what
# it's like. Returns the y below.
func _paint_choice(x: float, y: float, w: float, kind: String, title: String, cols: int) -> float:
	text("gamefont_small", title, Vector2(x, y), "Left", ACCENT)
	y += 20 * u
	var opts: Array = CharacterLooks.starter_options().get(kind, [])
	var gap := 5 * u
	var bw := (w - gap * (cols - 1)) / cols
	for i in opts.size():
		var o: Dictionary = opts[i]
		var label := str(o["label"]).trim_suffix(" Armor") if kind == "armor" else str(o["label"])
		button(Rect2(x + (i % cols) * (bw + gap), y + (i / cols) * (26 * u + gap), bw, 26 * u), label,
				"gear:%s:%s" % [kind, o["id"]], str(_choice.get(kind, "")) == str(o["id"]))
	y += ceili(float(opts.size()) / cols) * (26 * u + gap) + 2 * u
	var picked := str(_choice.get(kind, ""))
	var name := _option_item_name(kind)
	if kind == "armor":
		var armor := CharacterLooks.find_option("armor", picked)
		name = _armor_name(armor) if not (armor.get("pieces", []) as Array).is_empty() else "No Armor"
	text("gamefont_small", fit_text("gamefont_small", name, w), Vector2(x, y), "Left", TEXT)
	y += 18 * u
	var role := str(ROLES.get(picked, ""))
	if role.contains("%d"):
		role = role % int(CharacterLooks.starter_options().get("unarmored_credits", 0))
	# A Wookiee or an Ithorian shows their own species' set of its weight
	# (docs/ARMOR.md, Species sets): said, as the stage shows it.
	var sp_name := str(_current_species().get("name", ""))
	if kind == "armor" and picked != "unarmored" and SPECIES_CLOTHES.has(str(_current_species().get("id", ""))):
		role += " On a %s, it looks like their own %s armor." % [sp_name, picked]
	return wrapped_text("gamefont_tiny", role, Vector2(x, y), w, DIM) + 12 * u


# The item a weapon choice gives (its catalog name).
func _option_item_name(kind: String) -> String:
	var pieces: Array = CharacterLooks.find_option(kind, str(_choice.get(kind, ""))).get("pieces", [])
	if pieces.is_empty():
		return ""
	var item := str((pieces[0] as Dictionary)["item"])
	return str((_defs.get(item, {}) as Dictionary).get("name", item))


# An armor choice's set, by its chest's name ("Padded Chestplate": "Padded
# Armor").
func _armor_name(option: Dictionary) -> String:
	for piece: Dictionary in option.get("pieces", []):
		if str(piece["slot"]) == "chest":
			var n := str((_defs.get(str(piece["item"]), {}) as Dictionary).get("name", ""))
			for tail: String in [" Chest Plate", " Chestplate", " Chest"]:
				n = n.trim_suffix(tail)
			if n != "":
				return n + " Armor"
	return str(option.get("label", ""))


static func _thousands(n: int) -> String:
	var s := str(absi(n))
	var out := ""
	while s.length() > 3:
		out = "," + s.right(3) + out
		s = s.left(s.length() - 3)
	return ("-" if n < 0 else "") + s + out


func _paint_sliders(x: float, y: float, w: float, groups: Array) -> void:
	if _stage == null:
		return
	var items: Array = []
	var seen := {}
	for c: Dictionary in _stage.species_meta.get("customizations", []):
		if str(c.get("type", "")) != "hslider" or bool(c.get("discrete", false)):
			continue
		if not groups.has(str(c.get("group", ""))):
			continue
		var cname := str(c.get("name", ""))
		if seen.has(cname):
			continue
		seen[cname] = true
		items.append(cname)
	if items.is_empty():
		text("gamefont_small", "No sliders in this category.", Vector2(x, y + 12 * u), "Left", DIM)
		return
	const PER_PAGE := 8
	var pages := maxi(1, ceili(float(items.size()) / PER_PAGE))
	_face_page = clampi(_face_page, 0, pages - 1)
	var slice := items.slice(_face_page * PER_PAGE, (_face_page + 1) * PER_PAGE)
	for i in slice.size():
		var cname: String = slice[i]
		var sy := y + i * 44 * u
		var val := float(_sliders.get(cname, 0.5))
		text("gamefont_small", cname.replace("_", " ").capitalize(), Vector2(x, sy), "Left", TEXT)
		var track := Rect2(Vector2(x, sy + 20 * u), Vector2(w - 48 * u, 10 * u))
		draw_rect(track, ui(Color(0.02, 0.03, 0.06, 0.9)))
		draw_rect(Rect2(track.position, Vector2(track.size.x * val, track.size.y)), ui(RING))
		draw_rect(track, ui(Color(0.55, 0.6, 0.7)), false, maxf(1.0, u))
		var knob := Rect2(track.position.x + track.size.x * val - 4 * u, track.position.y - 4 * u, 8 * u,
				track.size.y + 8 * u)
		draw_rect(knob, ui(Color(0.88, 0.92, 1.0)))
		draw_rect(knob, ui(Color(0.08, 0.12, 0.2)), false, maxf(1.0, u))
		text("gamefont_small", "%d%%" % roundi(val * 100.0), Vector2(track.end.x + 8 * u, sy + 16 * u), "Left", DIM)
		region(Rect2(track.position - Vector2(6, 8) * u, track.size + Vector2(12, 16) * u), "cslider:" + cname)
	if pages > 1:
		var py := y + 368 * u
		button(Rect2(x, py, 70 * u, 28 * u), "< Prev", "page:-1", false, false, _face_page > 0)
		text("gamefont_small", "Page %d / %d" % [_face_page + 1, pages], Vector2(x + 150 * u, py + 5 * u), "Center", DIM)
		button(Rect2(x + w - 70 * u, py, 70 * u, 28 * u), "Next >", "page:1", false, false, _face_page + 1 < pages)


func _paint_colors(x: float, y: float, w: float) -> void:
	# Every colour the species has, a page at a time when they don't all fit.
	const COLS := 16
	const ROOM := 360.0  # (u) above the page buttons
	var pages: Array = [[]]
	var used := 0.0
	for cv: Dictionary in _color_vars:
		var h := 18.0 + ceilf(float(mini(int(cv["count"]), SWATCH_LIMIT)) / COLS) * 20.0 + 10.0
		if used + h > ROOM and not (pages.back() as Array).is_empty():
			pages.append([])
			used = 0.0
		(pages.back() as Array).append(cv)
		used += h
	_color_page = clampi(_color_page, 0, pages.size() - 1)
	var cy := y
	var cell := (w - 4 * u) / COLS
	for cv: Dictionary in pages[_color_page]:
		var vname: String = cv["variable"]
		text("gamefont_small", str(cv["label"]), Vector2(x, cy), "Left", TEXT)
		cy += 18 * u
		var pal: PackedByteArray = cv["palette"]
		var count := mini(int(cv["count"]), SWATCH_LIMIT)
		var cur := int(_colors.get(vname, 0))
		for idx in count:
			var r := Rect2(Vector2(x + (idx % COLS) * cell, cy + (idx / COLS) * 20 * u), Vector2(cell - 3 * u, 16 * u))
			draw_rect(r, Color8(pal[idx * 3], pal[idx * 3 + 1], pal[idx * 3 + 2]))
			draw_rect(r, Color(0, 0, 0, 0.45), false, maxf(1.0, u * 0.5))
			if idx == cur:
				draw_rect(r.grow(1.5 * u), ui(ACCENT), false, maxf(2.0, u * 1.5))
			region(r, "color:%s:%d" % [vname, idx])
		cy += (ceili(float(count) / COLS) * 20 + 10) * u
	if pages.size() > 1:
		var py := y + 368 * u
		button(Rect2(x, py, 70 * u, 28 * u), "< Prev", "cpage:-1", false, false, _color_page > 0)
		text("gamefont_small", "Page %d / %d" % [_color_page + 1, pages.size()], Vector2(x + w * 0.5, py + 5 * u), "Center", DIM)
		button(Rect2(x + w - 70 * u, py, 70 * u, 28 * u), "Next >", "cpage:1", false, false, _color_page + 1 < pages.size())


func _paint_hair(x: float, y: float, w: float) -> void:
	text("gamefont_small", "Hair Style", Vector2(x, y), "Left", ACCENT)
	var hair_label := "Bald" if _hair_idx < 0 else str(_hairs[_hair_idx]["name"])
	button(Rect2(x, y + 24 * u, 60 * u, 30 * u), "<", "hair:-1", false, false, not _hairs.is_empty())
	text("gamefont_medium", hair_label, Vector2(x + w * 0.5, y + 28 * u), "Center", TEXT)
	button(Rect2(x + w - 60 * u, y + 24 * u, 60 * u, 30 * u), ">", "hair:1", false, false, not _hairs.is_empty())

	var dy := y + 80 * u
	for d: Dictionary in _discrete_vars:
		var vname := str(d["variable"])
		var val := int(_colors.get(vname, 0))
		text("gamefont_small", str(d["name"]), Vector2(x, dy), "Left", TEXT)
		button(Rect2(x + w - 120 * u, dy - 4 * u, 40 * u, 26 * u), "-", "disc:%s:-1" % vname)
		text("gamefont_small", "%d/%d" % [val + 1, int(d.get("max_count", 1))], Vector2(x + w - 60 * u, dy), "Center", ACCENT)
		button(Rect2(x + w - 40 * u, dy - 4 * u, 40 * u, 26 * u), "+", "disc:%s:1" % vname)
		dy += 36 * u


func _paint_traits(x: float, y: float, w: float, sp: Dictionary) -> void:
	text("gamefont_medium", str(sp.get("name", "")), Vector2(x, y), "Left", ACCENT)
	text("gamefont_small", "Height range: %.2f - %.2f m" % [
			float(sp.get("male_height", 1.78)) * float(sp.get("scale_min", 0.88)),
			float(sp.get("male_height", 1.78)) * float(sp.get("scale_max", 1.12))],
			Vector2(x, y + 32 * u), "Left", TEXT)
	var hidden: PackedStringArray = sp.get("hidden_slots", PackedStringArray())
	var gear_text := "Wears all armor" if hidden.is_empty() \
			else "Wears all armor; not shown: " + ", ".join(hidden)
	# Wrapped to the panel: a species hiding several slots ran off its edge.
	var ty := wrapped_text("gamefont_small", gear_text, Vector2(x, y + 60 * u), w,
			ACCENT if not hidden.is_empty() else DIM)
	ty += 14 * u
	var summary := str(sp.get("traits", ""))
	for part in summary.split("; ", false):
		ty = wrapped_text("gamefont_small", "• " + part, Vector2(x, ty), w, TEXT) + 8 * u


func _on_click(id: String, at: Vector2) -> void:
	_error_msg = ""
	if id.begins_with("sp:"):
		_species_idx = int(id.substr(3))
		_face_page = 0
		_char_name = _random_name()
		_reload_species()
	elif id.begins_with("gender:"):
		if id.substr(7) == _gender:
			return
		# The other gender's body, keeping what was chosen where it has the
		# same choice (a slider, a colour, a numbered style, the hair style
		# by name), not starting over.
		var sliders := _sliders.duplicate()
		var colors := _colors.duplicate()
		var hair_name := str(_hairs[_hair_idx]["name"]) if _hair_idx >= 0 and _hair_idx < _hairs.size() else ""
		var was_bald := _hair_idx < 0
		_gender = id.substr(7)
		_reload_species()
		for k: String in sliders:
			if _sliders.has(k):
				_sliders[k] = sliders[k]
		for cv: Dictionary in _color_vars:
			var v := str(cv["variable"])
			if colors.has(v):
				_colors[v] = clampi(int(colors[v]), 0, mini(int(cv["count"]), SWATCH_LIMIT) - 1)
		for d: Dictionary in _discrete_vars:
			var v := str(d["variable"])
			if colors.has(v):
				_colors[v] = clampi(int(colors[v]), 0, maxi(1, int(d.get("max_count", 1))) - 1)
		var hair_was := _hair_idx
		if was_bald and _allow_bald:
			_hair_idx = -1
		else:
			for i in _hairs.size():
				if str(_hairs[i]["name"]) == hair_name:
					_hair_idx = i
		if _hair_idx != hair_was:
			_stage.set_hair(str(_hairs[_hair_idx]["gltf"]) if _hair_idx >= 0 else "", _colors)
			_color_vars = _color_vars.filter(func(cv: Dictionary) -> bool: return not bool(cv["hair"]))
			var seen := {}
			for cv: Dictionary in _color_vars:
				seen[str(cv["variable"])] = true
			if _hair_idx >= 0:
				_register_hair_colors(seen)
			_order_color_vars()
			for cv: Dictionary in _color_vars:  # the hair's colours as they were
				var v := str(cv["variable"])
				if bool(cv["hair"]) and colors.has(v):
					_colors[v] = clampi(int(colors[v]), 0, mini(int(cv["count"]), SWATCH_LIMIT) - 1)
		_apply_to_stage()
	elif id.begins_with("tab:"):
		_tab = int(id.substr(4))
		_apply_outfit()  # (the helmet off for the face)
	elif id.begins_with("phase:"):
		_phase = clampi(int(id.substr(6)), 0, STEPS.size() - 1)
		_apply_outfit()
	elif id == "outfit":
		_outfit = OUTFITS[(OUTFITS.find(_outfit) + 1) % OUTFITS.size()]
		_apply_outfit()
	elif id.begins_with("gear:"):
		var parts := id.split(":")
		_choice[parts[1]] = parts[2]
		if parts[1] != "armor":
			_held = parts[1]  # (in hand, to see)
		_outfit = "gear"
		_apply_outfit()
	elif id == "cam_toggle":
		_camera_face = not _camera_face
		_apply_outfit()
	elif id.begins_with("page:"):
		_face_page = maxi(0, _face_page + int(id.substr(5)))
	elif id.begins_with("cpage:"):
		_color_page = maxi(0, _color_page + int(id.substr(6)))
	elif id.begins_with("cslider:"):
		_on_drag(id, at)
	elif id.begins_with("color:"):
		var parts := id.split(":")
		_colors[parts[1]] = int(parts[2])
		_apply_to_stage()
	elif id.begins_with("hair:"):
		if not _hairs.is_empty():
			var step := int(id.substr(5))
			var min_idx := -1 if _allow_bald else 0
			var span := _hairs.size() - min_idx
			_hair_idx = min_idx + posmod(_hair_idx - min_idx + step, span)
			_stage.set_hair(str(_hairs[_hair_idx]["gltf"]) if _hair_idx >= 0 else "", _colors)
			# This style's colours in place of the last one's.
			_color_vars = _color_vars.filter(func(cv: Dictionary) -> bool: return not bool(cv["hair"]))
			var seen := {}
			for cv: Dictionary in _color_vars:
				seen[str(cv["variable"])] = true
			if _hair_idx >= 0:
				_register_hair_colors(seen)
			_order_color_vars()
			_apply_to_stage()
	elif id.begins_with("disc:"):
		var parts := id.split(":")
		var vname := parts[1]
		var step := int(parts[2])
		# Round its choices (no numbers past the last real one).
		var count := 1
		for d: Dictionary in _discrete_vars:
			if str(d["variable"]) == vname:
				count = maxi(1, int(d.get("max_count", 1)))
		_colors[vname] = posmod(int(_colors.get(vname, 0)) + step, count)
		_apply_to_stage()
	elif id == "rand_name":
		_char_name = _random_name()
	elif id == "rand_look":
		_randomize_look()
	elif id == "gm":
		_gm = gm_allowed and not _gm
	elif id == "create":
		_submit()
	elif id == "back":
		visible = false
		closed.emit()


func _on_drag(id: String, at: Vector2) -> void:
	if not id.begins_with("cslider:"):
		return
	var area := Rect2()
	for r: Dictionary in _regions:
		if r["id"] == id:
			area = r["rect"]
	if area.size.x <= 0:
		return
	var cname := id.substr(8)
	_sliders[cname] = clampf((at.x - area.position.x - 6 * u) / (area.size.x - 12 * u), 0.0, 1.0)
	_apply_to_stage()


func _randomize_look() -> void:
	for k: String in _sliders:
		_sliders[k] = randf()
	for cv: Dictionary in _color_vars:
		var count := int(cv["count"])
		if count <= 0:
			continue  # (and never `% 0`: an integer divide-by-zero kills the release build)
		_colors[str(cv["variable"])] = randi() % mini(count, SWATCH_LIMIT)
	if not _hairs.is_empty():
		var min_idx := -1 if _allow_bald else 0
		_hair_idx = randi_range(min_idx, _hairs.size() - 1)
		_stage.set_hair(str(_hairs[_hair_idx]["gltf"]) if _hair_idx >= 0 else "", _colors)
	_apply_to_stage()


func _submit() -> void:
	var trimmed := _char_name.strip_edges()
	if trimmed.length() < 2:
		_error_msg = "Name must be at least 2 characters"
		return
	# The rules the server holds new names to (swbfo.com/rules): no offensive
	# names, none that pass for staff.
	var problem := SwbfoCharacterStore.name_problem(trimmed)
	if problem != "":
		_error_msg = problem
		return
	if _store == null:
		return
	var sp := _current_species()
	var rec: Dictionary = _store.create_character(trimmed, str(sp["id"]), _gender,
			JSON.stringify(_appearance()), "Mos Eisley", Vector3(-3480.0, 5.0, -4794.0), 0.0)
	if rec.is_empty():
		_error_msg = _store.get_last_error()
		return
	if _gm and gm_allowed:
		_store.set_game_master(int(rec["id"]), true)
		rec["gm"] = true
	visible = false
	character_created.emit(rec)


# The new character as the server's to make it: its look, and the starting
# gear picked ("starter": the server takes it out, gives the gear and keeps
# none of it in the look; core take_starter_choice).
func _appearance() -> Dictionary:
	var compact_sliders := {}
	for k: String in _sliders:
		var v := float(_sliders[k])
		if absf(v - 0.5) > 0.005:
			compact_sliders[k] = snappedf(v, 0.001)
	return {
		"height": snappedf(float(_sliders.get("height", 0.5)), 0.001),
		"sliders": compact_sliders,
		"colors": _colors,
		"hair": str(_hairs[_hair_idx]["id"]) if _hair_idx >= 0 and _hair_idx < _hairs.size() else "",
		"starter": CharacterLooks.format_choice(_choice),
	}


func _random_name() -> String:
	var sp_id := str(_current_species().get("id", "human"))
	var pool: Array = NAME_PREFIXES.get(sp_id, NAME_PREFIXES["human"])
	return str(pool[randi() % pool.size()]) + str(NAME_SUFFIXES[randi() % NAME_SUFFIXES.size()])  # nonzero: NAME_PREFIXES' lists


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		var id := _region_at(event.position)
		if event.pressed and id == "":
			_turntable_dragging = true
			accept_event()
			return
		elif not event.pressed and _turntable_dragging:
			_turntable_dragging = false
			accept_event()
			return
	elif event is InputEventMouseMotion and _turntable_dragging:
		if _stage != null:
			_stage.rotate_by(event.relative.x * 0.012)
		accept_event()
		return
	elif event is InputEventKey and event.pressed:
		var key := event as InputEventKey
		if key.physical_keycode == KEY_ESCAPE:
			visible = false
			closed.emit()
			accept_event()
			return
		elif key.physical_keycode == KEY_BACKSPACE:
			if _char_name.length() > 0:
				_char_name = _char_name.substr(0, _char_name.length() - 1)
				queue_redraw()
			accept_event()
			return
		elif key.unicode >= 32 and key.unicode < 127 and _char_name.length() < 20:
			var ch := char(key.unicode)
			if ch in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -'":
				_char_name += ch
				queue_redraw()
				accept_event()
				return
	super._gui_input(event)
