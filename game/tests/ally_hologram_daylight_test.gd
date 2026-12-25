# Admin report 294 (a city battle in Mos Espa at midday, playing the
# Separatists, riding a STAP): "my allies are missing their holograms". A
# battle droid 15 m ahead in plain view and a dwarf spider droid beside the
# player had nothing over them.
#
# They had them. A live run of the same battle (a hosted world, the
# Separatists picked, on foot and on a swoop) found every ally's insignia
# made, shown, laid out over his head and in view, mounted or not. But each
# was drawn by adding its color to what's behind it: a purple insignia at
# 0.75 is a few tenths, and sunlit sand or a whitewashed wall is several
# times brighter, so after the tonemapper only a pale ghost of the sand's own
# cream was left (the same run's screenshots: plainly purple over shade,
# all but gone over sunlit ground). Now each also covers part of what's
# behind it (TeamTags.COVER, premultiplied alpha), so its own color shows in
# the sun, and over the dark it looks as it did.
#
# Checks, with what's behind a hologram as light (linear, before the
# tonemapper) and each drawn material's own blend:
#  - a city battle's ally (its side's color, health and shield, as
#    GameSession shows it) and a match's (blue, no vitals) 15 m off in plain
#    view, over sunlit sand: drawn in its own color, at least READS of the way
#    from the sand's color to its own (this fails against HEAD: about 0.12);
#  - its shield's ring the same;
#  - over the dark: drawn as it was (its glow on what's behind, to 3%);
#  - a friend behind a wall: greyed, covering less than seen but still drawn;
#    an enemy behind it: faded away, covering nothing;
#  - a place's flat symbol (a quest giver's mark) is drawn the same way.
#   godot --headless --path game --script res://tests/ally_hologram_daylight_test.gd
extends SceneTree

const OverheadStack = preload("res://rendering/overhead_stack.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")

# Light behind a hologram, linear: sunlit sand at midday (AgX shows it about
# 0.85 of white), and a night street.
const SUNLIT_SAND := Color(2.4, 2.25, 2.0)
const NIGHT := Color(0.02, 0.02, 0.03)
const WALL_Z := -10.0
# How far from the sand's color toward its own a hologram must be drawn to
# read as that color (by chromaticity; about 0.12 added alone).
const READS := 0.4

var _failed := 0
var _camera: Camera3D
var _open := func(_from: Vector3, _to: Vector3) -> float: return -1.0
# A wall across the view 10 m ahead, as enemy_hologram_cover_test's.
var _wall := func(from: Vector3, to: Vector3) -> float:
	if (from.z - WALL_Z) * (to.z - WALL_Z) >= 0.0:
		return -1.0
	var t := (from.z - WALL_Z) / (from.z - to.z)
	var hit := from.lerp(to, t)
	return t if absf(hit.x) <= 3.0 and hit.y <= 10.0 else -1.0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


func _body(world: Node3D, at: Vector3) -> Node3D:
	var body := Node3D.new()
	world.add_child(body)
	body.position = at
	var mesh := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(0.5, 1.8, 0.4)
	mesh.mesh = box
	mesh.position = Vector3(0, 0.9, 0)
	body.add_child(mesh)
	return body


# The insignia models, from whichever exported map has them (as HubUI's).
func _models() -> String:
	var maps := DirAccess.open("res://imported_assets/maps")
	if maps == null:
		return ""
	for map_name: String in maps.get_directories():
		var models := "maps/%s/models/" % map_name
		if FileAccess.file_exists("res://imported_assets/" + models + "com_icon_cis.gltf") \
				and FileAccess.file_exists("res://imported_assets/" + models + "com_icon_republic.gltf"):
			return models
	return ""


# What a material draws over `behind` (linear light): [its own light, the
# share of what's behind left], by its blend. Added (HEAD's): its color times
# its alpha on all of what's behind. Premultiplied: its glow on what's behind
# times (1 - cover).
func _blend(material: Material) -> Array:
	if material is BaseMaterial3D:
		var standard := material as BaseMaterial3D
		var c := standard.albedo_color
		var added := standard.blend_mode == BaseMaterial3D.BLEND_MODE_ADD
		var own := c.srgb_to_linear() * c.a
		return [Color(own.r, own.g, own.b), 1.0 if added else 1.0 - c.a]
	var shader := material as ShaderMaterial
	var color: Color = shader.get_shader_parameter("color")
	var code := shader.shader.code
	var premul := code.contains("blend_premul_alpha")
	var lin := color.srgb_to_linear()
	var cover := float(shader.get_shader_parameter("cover")) if premul else 0.0
	return [Color(lin.r * color.a, lin.g * color.a, lin.b * color.a), 1.0 - clampf(cover, 0.0, 1.0)]


static func _lum(c: Color) -> float:  # (luminance)
	return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b


# Every material drawn on `pivot`'s visible meshes.
func _drawn_materials(pivot: Node3D) -> Array:
	var out: Array = []
	for mesh: MeshInstance3D in pivot.find_children("*", "MeshInstance3D", true, false):
		if not mesh.is_visible_in_tree():
			continue
		if mesh.material_override != null:
			out.append(mesh.material_override)
			continue
		for s in mesh.mesh.get_surface_count():
			var m := mesh.get_surface_override_material(s)
			if m != null:
				out.append(m)
	return out


# Chromaticity: a color's share of each primary (its hue and saturation,
# whatever its brightness).
static func _chroma(c: Color) -> Vector3:
	var sum := maxf(0.0001, c.r + c.g + c.b)
	return Vector3(c.r, c.g, c.b) / sum


# How far what `material` draws over `behind` has gone from the color of
# what's behind toward its own (0: behind's color, 1: its own), by
# chromaticity: the tonemapper keeps hue, and a hologram reads by its color.
func _toward(material: Material, behind: Color) -> float:
	var b := _blend(material)
	var own: Color = b[0]
	var drawn: Color = own + behind * float(b[1])
	var from := _chroma(behind)
	var way := _chroma(own) - from
	return (_chroma(drawn) - from).dot(way) / maxf(0.000001, way.length_squared())


# The least, over `pivot`'s drawn materials (but `skip`), of _toward.
func _worst_toward(pivot: Node3D, behind: Color, skip: Material = null) -> float:
	var worst := INF
	for m: Material in _drawn_materials(pivot):
		if m != skip:
			worst = minf(worst, _toward(m, behind))
	return worst


# How far, at most, over the dark, what's drawn differs from its glow added
# to what's behind (as HEAD drew it).
func _dark_change(pivot: Node3D, behind: Color) -> float:
	var most := 0.0
	for m: Material in _drawn_materials(pivot):
		var b := _blend(m)
		var now: Color = b[0] + behind * float(b[1])
		var was: Color = b[0] + behind
		most = maxf(most, absf(_lum(now) - _lum(was)))
	return most


func _frames(tags: TeamTags, id: int, body: Node3D, side: String, friend: bool, tint: Color, vitals: bool,
		raycast: Callable, frames := 40) -> void:
	for i in frames:
		tags.show(id, body, side, friend, true, 2.25, tint)
		if vitals:
			tags.set_vitals(id, 0.8, 1.0)
		tags.update(_camera, 0.016, raycast)
		OverheadStack.layout_all()


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	_camera = Camera3D.new()
	world.add_child(_camera)
	_camera.current = true
	_camera.fov = 65.0
	_camera.far = 4000.0
	_camera.position = Vector3(0, 4.0, 0)  # (a chase camera over a STAP)
	_camera.rotation = Vector3.ZERO
	var models := _models()
	_check(models != "", "the insignia models are exported (%s)" % models)
	if models == "":
		_finish()
		return
	var tags := TeamTags.new("res://imported_assets", {"images": {
			"cis": models + "com_icon_cis.gltf", "republic": models + "com_icon_republic.gltf", "quest": "gen:quest"}})

	# --- a city battle's ally, 15 m ahead in plain view ----------------------
	var ally := _body(world, Vector3(1, 0, -15))
	var purple := CityBattleHud.side_color(3, 3)
	_frames(tags, 1, ally, "cis", true, purple, true, _open)
	var pivot := ally.get_node("team_tag") as Node3D
	_check(pivot.is_visible_in_tree() and not _camera.is_position_behind(pivot.global_position),
			"the ally's insignia is shown and in view")
	var shield_ring: MeshInstance3D = null
	for mesh: MeshInstance3D in pivot.find_children("*", "MeshInstance3D", true, false):
		if mesh.material_override is ShaderMaterial and (mesh.material_override as ShaderMaterial).shader.code.contains("crackle"):
			shield_ring = mesh
	_check(shield_ring != null and shield_ring.visible, "its shield's ring is up")
	var share := _worst_toward(pivot, SUNLIT_SAND, shield_ring.material_override if shield_ring != null else null)
	_check(share >= READS, "over sunlit sand it's drawn in its own color, %.2f of the way from the sand's (added alone, about 0.12)" % share)
	if shield_ring != null:
		var ring_share := _toward(shield_ring.material_override, SUNLIT_SAND)
		_check(ring_share >= READS, "its shield's ring too (%.2f)" % ring_share)
	var dark := _dark_change(pivot, NIGHT)
	_check(dark <= 0.03, "over the dark it's drawn as it was (%.4f off its glow added)" % dark)

	# --- a match's ally: blue, no vitals -------------------------------------
	var soldier := _body(world, Vector3(-1, 0, -15))
	_frames(tags, 2, soldier, "republic", true, Color(0, 0, 0, 0), false, _open)
	var soldier_pivot := soldier.get_node("team_tag") as Node3D
	share = _worst_toward(soldier_pivot, SUNLIT_SAND)
	_check(share >= READS, "a match's ally over sunlit sand: in its own color (%.2f)" % share)
	dark = _dark_change(soldier_pivot, NIGHT)
	_check(dark <= 0.03, "and over the dark as it was (%.4f)" % dark)
	var seen_cover := 0.0  # (in view: before the wall, whose rays reach every tag)
	for m: Material in _drawn_materials(soldier_pivot):
		seen_cover = maxf(seen_cover, 1.0 - float(_blend(m)[1]))

	# --- behind a wall: a friend greyed, an enemy faded away ------------------
	var hidden_friend := _body(world, Vector3(0, 0, -20))
	_frames(tags, 3, hidden_friend, "republic", true, Color(0, 0, 0, 0), false, _wall, 90)
	var friend_pivot := hidden_friend.get_node("team_tag") as Node3D
	var friend_cover := 0.0
	for m: Material in _drawn_materials(friend_pivot):
		friend_cover = maxf(friend_cover, 1.0 - float(_blend(m)[1]))
	_check(friend_pivot.is_visible_in_tree() and friend_cover > 0.0 and friend_cover < seen_cover,
			"a friend behind the wall: greyed, still drawn, covering less than one in view (%.2f < %.2f)" % [friend_cover, seen_cover])
	var enemy := _body(world, Vector3(0.5, 0, -20))
	_frames(tags, 4, enemy, "cis", false, Color(0, 0, 0, 0), false, _wall, 90)
	var enemy_pivot := enemy.get_node("team_tag") as Node3D
	var covers := 0.0
	for m: Material in _drawn_materials(enemy_pivot):
		covers = maxf(covers, 1.0 - float(_blend(m)[1]))
	_check(not enemy_pivot.is_visible_in_tree() and covers <= 0.001,
			"an enemy behind the wall: faded away, covering nothing (%.3f)" % covers)

	# --- a place's flat symbol ------------------------------------------------
	var anchor := Node3D.new()
	world.add_child(anchor)
	anchor.position = Vector3(3, 0, -15)
	_frames(tags, 5, anchor, "quest", true, Color(1.0, 0.85, 0.2), false, _open)
	var place_pivot := anchor.get_node("team_tag") as Node3D
	share = _worst_toward(place_pivot, SUNLIT_SAND)
	_check(share >= READS, "a quest giver's mark over sunlit sand: in its own color (%.2f)" % share)
	_finish()


func _finish() -> void:
	print("PASS" if _failed == 0 else "FAILED: %d" % _failed)
	quit(0 if _failed == 0 else 1)
