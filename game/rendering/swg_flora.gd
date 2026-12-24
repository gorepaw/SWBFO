# Galaxies' procedural ground cover around the player: trees and rocks
# (collidable), bushes and ferns (non-collidable), grass (radial) and the far
# cards (far radial), as the planet's terrain file grows them
# (swgtool export-flora: <bake>.flora, <bake>.flora.json, <bake>_flora/).
#
# The collidable kind (trees, rocks) is where swgtool grew it (<bake>.trees,
# core::FloraTrunks), which the server collides with too: drawn exactly where
# it stops you. The others (and the collidable kind of an older export
# without the file) are grown here.
#
# Each kind is placed as Galaxies places it, on a grid of tiles of its size:
# a tile takes the flora its sample has (the layers'), and grows one of its
# family's children (by weight) with the family's density for a chance,
# somewhere in the tile, turned and scaled at random. The randomness comes from
# the tile's coordinates, so every client grows the same planet. ASSUMPTION:
# Galaxies' own generator and seeds aren't known; the placement is this one.
# Drawn in blocks of tiles around the player (a MultiMesh per model a block),
# built a few a frame as the player moves.
class_name SwgFlora
extends Node3D

const ViewDistance = preload("res://rendering/view_distance.gd")

const KIND_COLLIDABLE := 0
const KIND_NON_COLLIDABLE := 1
const KIND_RADIAL := 2
const KIND_FAR_RADIAL := 3
# Per kind: block size (meters), how far it's drawn (past Galaxies' 128 m for
# trees: our view reaches further; times the player's View Distance, _reach),
# and a fade at the end.
const BLOCK := [96.0, 48.0, 16.0, 252.0]
const REACH := [260.0, 70.0, 32.0, 700.0]
const NEAR := [0.0, 0.0, 0.0, 105.0]
# A far card (a distant forest on one card) shows only from NEAR out and
# from FAR_HEIGHTS times its own height, faded in over FAR_FADE m: Endor's
# redwoods are 55-125 m wide and twice as tall, and one within a few hundred
# meters was a dark wall across the view, the gaps between its trees holes
# in it. (Naboo's, 30 m, show from NEAR; Endor's from 500 m and more.)
const FAR_FADE := 30.0
const FAR_HEIGHTS := 2.0
# The far cards' shader: as the others' material (the texture cut out by its
# alpha, both sides), each card dithered in by its own distance and height.
# (A material's object fade can't: in a MultiMesh it measures from the block.)
const FAR_CARD_SHADER := """
shader_type spatial;
render_mode cull_disabled;
uniform sampler2D albedo_texture : source_color, filter_linear_mipmap;
uniform float near = 105.0;
uniform float heights = 2.0;
uniform float fade_width = 30.0;
varying float fade;
void vertex() {
	// Its root's distance in view space (MODEL_MATRIX and the camera's world
	// position part ways away from the origin in a double-precision build).
	float away = length((MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz);
	float begin = max(near, heights * length(MODEL_MATRIX[1].xyz));
	fade = clamp((away - begin) / fade_width, 0.0, 1.0);
}
void fragment() {
	vec4 color = texture(albedo_texture, UV);
	float noise = fract(52.9829189 * fract(dot(FRAGCOORD.xy, vec2(0.06711056, 0.00583715))));
	if (color.a < 0.5 || fade <= noise) {
		discard;
	}
	ALBEDO = color.rgb;
}
"""
const BUILDS_PER_FRAME := 3

static var _far_card_shader: Shader

var _samples := 0
var _spacing := 4.0
var _origin := Vector2.ZERO   # Galaxies x, z of sample (0, 0)
var _data := PackedByteArray()
var _kinds: Array = []         # the JSON's kinds
var _dir := ""
var _terrain: Object
var _models := {}              # glTF file -> Mesh (null: failed)
var _cards := {}               # texture file -> Mesh (crossed cards)
var _blocks := {}              # Vector3i(kind, bx, bz) -> Node3D
var _wanted: Array[Vector3i] = []
var _last_focus := Vector2(INF, INF)
var _last_focus_y := INF
var _last_over := 0.0  # how high over the ground the focus was then

# Bug report 99: a ship flying high over the ground built blocks it was too
# far over to see, three a frame. Higher than ALOFT m over the ground, a
# block's distance takes in the height: one past its visibility range (and
# its margin, VIEW_MARGIN of it) isn't built. FLORA_TOP: how far over its
# sampled ground a block's middle may be (the tallest trees, the ground
# between samples).
const ALOFT := 40.0
const FLORA_TOP := 60.0
const VIEW_MARGIN := 0.1
# <bake>.trees (core::FloraTrunks), or {}: its bytes, grid and models, and
# where its offsets and instances begin.
var _trees := {}
# Player structures' clear circles (Vector3(x, z, radius), game space): no
# flora grows in them (set_clearings).
var _clearings: Array[Vector3] = []
# Only the trees and rocks that stop you (the trees file's), none of the rest:
# Ground Cover off still shows what's in the way.
var trees_only := false
# The player's View Distance when this planet's flora was set up (it holds for
# the planet: blocks built at one reach aren't kept or dropped at another).
var _reach_scale := ViewDistance.scale


# False if the planet has no flora exported (an older export).
func setup(bake: String, terrain: Object) -> bool:
	if not bake.is_absolute_path():
		bake = "res://" + bake  # (the session's are relative to the project)
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".flora.json"))
	if not meta is Dictionary or terrain == null:
		return false
	_data = FileAccess.get_file_as_bytes(bake + ".flora")
	_samples = int(terrain.get_samples())
	_spacing = float(terrain.get_spacing())
	_origin = terrain.get_origin()
	if _data.size() != _samples * _samples * 4 or int(meta.get("samples", 0)) != _samples:
		printerr("flora doesn't match the terrain's bake: export it again (swgtool export-flora)")
		return false
	_kinds = meta["kinds"]
	_dir = bake.get_base_dir() + "/" + str(meta["dir"])
	_terrain = terrain
	_trees = _load_trees(bake + ".trees")
	return true


# The file's header and models, its bytes kept for the blocks to read ({}:
# none, or not one of ours).
static func _load_trees(path: String) -> Dictionary:
	if not FileAccess.file_exists(path):
		return {}
	var bytes := FileAccess.get_file_as_bytes(path)
	if bytes.size() < 32 or bytes.slice(0, 4).get_string_from_ascii() != "SWTR" or bytes.decode_u32(4) != 1:
		printerr("flora: ", path, " isn't a trees file this reads: export it again (swgtool export-flora)")
		return {}
	var trees := {"bytes": bytes, "cell": bytes.decode_float(8), "x0": bytes.decode_s32(12),
			"z0": bytes.decode_s32(16), "w": bytes.decode_s32(20), "h": bytes.decode_s32(24)}
	var models: PackedStringArray = []
	var at := 32
	for m in bytes.decode_u32(28):
		var length := bytes[at]
		models.append(bytes.slice(at + 1, at + 1 + length).get_string_from_utf8())
		at += 1 + length + 8
	trees["models"] = models
	trees["offsets"] = at
	trees["instances"] = at + (int(trees["w"]) * int(trees["h"]) + 1) * 4
	return trees


# Player structures' clear circles (Vector3(game x, game z, radius)), where
# nothing grows (the core's World drops their trees and rocks alike), and
# the area (Rect2 of game x, z) whose ground they changed: the blocks there
# are grown again.
func set_clearings(circles: Array[Vector3], changed := Rect2()) -> void:
	var touched := changed
	for c in _clearings + circles:
		var box := Rect2(c.x - c.z, c.y - c.z, c.z * 2.0, c.z * 2.0)
		touched = box if touched.size == Vector2.ZERO else touched.merge(box)
	_clearings = circles
	if touched.size == Vector2.ZERO:
		return
	for key: Vector3i in _blocks.keys():
		var size: float = _block_size(key.x)
		# A block's tiles are in Galaxies x (the game's mirrored).
		var block := Rect2(-(key.y + 1) * size, key.z * size, size, size)
		if block.intersects(touched.grow(1.0)):
			var node: Node3D = _blocks[key]
			if node != null:
				node.queue_free()
			_blocks.erase(key)
	_last_focus = Vector2(INF, INF)  # (planned again: the blocks gone are wanted)


func _cleared(game: Vector3) -> bool:
	for c in _clearings:
		if Vector2(game.x - c.x, game.z - c.y).length_squared() <= c.z * c.z:
			return true
	return false


func block_count() -> int:
	return _blocks.size()


# Blocks still to be built round the focus.
func pending_count() -> int:
	return _wanted.size()


func update_focus(focus: Vector3, builds := BUILDS_PER_FRAME) -> void:
	if _kinds.is_empty():
		return
	# Galaxies x is the game's mirrored.
	var at := Vector2(-focus.x, focus.z)
	# (Up or down 8 m counts too while high over the ground.)
	var over := focus.y - float(_terrain.height_at(focus.x, focus.z)) if _terrain != null else 0.0
	var climbed := absf(focus.y - _last_focus_y) > 8.0 and maxf(over, _last_over) > ALOFT
	if at.distance_to(_last_focus) > 8.0 or climbed:
		_last_focus = at
		_last_focus_y = focus.y
		_last_over = over
		_plan(at, focus.y if over > ALOFT else -INF)
	var built := 0
	while built < builds and not _wanted.is_empty():
		var key: Vector3i = _wanted.pop_back()
		if not _blocks.has(key):
			_blocks[key] = _build_block(key)
			built += 1


# Which blocks each kind wants around `at` (nearest built first); the rest go.
# `height` (the focus's, game y; -INF: near the ground): high over the
# ground (a ship flying), a block too far below to be drawn (its visibility
# range) isn't wanted.
func _plan(at: Vector2, height := -INF) -> void:
	var aloft := height > -INF and _terrain != null
	var keep := {}
	var wanted: Array = []
	for kind in 4:
		if kind >= _kinds.size() or (_kinds[kind]["entries"] as Array).is_empty():
			continue
		if trees_only and (kind != KIND_COLLIDABLE or _trees.is_empty()):
			continue
		var size: float = _block_size(kind)
		var reach := _reach(kind)
		var near: float = NEAR[kind]
		var b0 := Vector2i(floori((at.x - reach) / size), floori((at.y - reach) / size))
		var b1 := Vector2i(floori((at.x + reach) / size), floori((at.y + reach) / size))
		for bz in range(b0.y, b1.y + 1):
			for bx in range(b0.x, b1.x + 1):
				var lo := Vector2(bx, bz) * size
				var nearest := Vector2(clampf(at.x, lo.x, lo.x + size), clampf(at.y, lo.y, lo.y + size))
				var farthest := maxf(absf(at.x - (lo.x + size * 0.5)), absf(at.y - (lo.y + size * 0.5))) + size * 0.71
				if nearest.distance_to(at) > reach or farthest < near:
					continue
				if aloft and not _within_view(at, height, nearest, lo, size, reach):
					continue
				var key := Vector3i(kind, bx, bz)
				keep[key] = true
				if not _blocks.has(key):
					wanted.append([nearest.distance_to(at), key])
	for key: Vector3i in _blocks.keys():
		if not keep.has(key):
			var node: Node3D = _blocks[key]
			if node != null:
				node.queue_free()
			_blocks.erase(key)
	wanted.sort_custom(func(a: Array, b: Array) -> bool: return a[0] > b[0])
	_wanted.clear()
	for w: Array in wanted:
		_wanted.append(w[1])


# How far a kind is drawn here: its REACH times the View Distance.
func _reach(kind: int) -> float:
	return float(REACH[kind]) * _reach_scale


# Whether a block (Galaxies x, z from `lo`, `size` across; `nearest` its
# point nearest the focus at `at`, `height` up) could be in its visibility
# range (`reach`, and its margin): its distance counted from its highest
# ground we sample (its corners, middle and nearest point) and what grows
# there (FLORA_TOP), so nothing that would be drawn is left out.
func _within_view(at: Vector2, height: float, nearest: Vector2, lo: Vector2, size: float, reach: float) -> bool:
	var top := -INF
	for p: Vector2 in [nearest, lo, lo + Vector2(size, 0.0), lo + Vector2(0.0, size), lo + Vector2(size, size),
			lo + Vector2(size, size) * 0.5]:
		top = maxf(top, float(_terrain.height_at(-p.x, p.y)))
	var gap := maxf(0.0, height - top - FLORA_TOP)
	return Vector2(nearest.distance_to(at), gap).length() <= reach * (1.0 + VIEW_MARGIN)


# The flora entry (an index into the kind's entries) at a Galaxies x, z; -1 none.
func _entry_at(kind: int, x: float, z: float) -> int:
	var c := roundi((x - _origin.x) / _spacing)
	var r := roundi((z - _origin.y) / _spacing)
	if c < 0 or r < 0 or c >= _samples or r >= _samples:
		return -1
	var value := _data[(r * _samples + c) * 4 + kind]
	return -1 if value == 255 else value


# A kind's blocks' size (m): the trees file's cells for the collidable kind.
func _block_size(kind: int) -> float:
	if kind == KIND_COLLIDABLE and not _trees.is_empty():
		return float(_trees["cell"])
	return BLOCK[kind]


# The trees file's cell (bx, bz): each tree or rock, turned at random (by
# where it stands), as the file has it.
func _place_trees(bx: int, bz: int, placed: Dictionary) -> void:
	var i := bx - int(_trees["x0"])
	var j := bz - int(_trees["z0"])
	if i < 0 or j < 0 or i >= int(_trees["w"]) or j >= int(_trees["h"]):
		return
	var bytes: PackedByteArray = _trees["bytes"]
	var cell := float(_trees["cell"])
	var models: PackedStringArray = _trees["models"]
	var c := j * int(_trees["w"]) + i
	var first := bytes.decode_u32(int(_trees["offsets"]) + c * 4)
	var end := bytes.decode_u32(int(_trees["offsets"]) + c * 4 + 4)
	var base := int(_trees["instances"])
	for k in range(first, end):
		var at := base + k * 6
		var u := bytes.decode_u16(at)
		var v := bytes.decode_u16(at + 2)
		var x := (bx + u / 65535.0) * cell
		var z := (bz + v / 65535.0) * cell
		var game := Vector3(-x, 0.0, z)
		if not _clearings.is_empty() and _cleared(game):
			continue
		game.y = float(_terrain.height_at(game.x, game.z))
		var basis := Basis(Vector3.UP, _rand(u, v, 7, 4) * TAU).scaled(Vector3.ONE * (bytes[at + 5] / 64.0))
		var mesh_key := models[bytes[at + 4]]
		if not placed.has(mesh_key):
			placed[mesh_key] = []
		(placed[mesh_key] as Array).append(Transform3D(basis, game))


func _build_block(key: Vector3i) -> Node3D:
	var kind := key.x
	var info: Dictionary = _kinds[kind]
	var entries: Array = info["entries"]
	var tile := maxf(0.5, float(info["tile_size"]))
	var size: float = _block_size(kind)
	var lo := Vector2(key.y, key.z) * size
	var t0 := Vector2i(ceili(lo.x / tile - 0.5), ceili(lo.y / tile - 0.5))
	var t1 := Vector2i(ceili((lo.x + size) / tile - 0.5) - 1, ceili((lo.y + size) / tile - 0.5) - 1)
	var seed := int(info.get("seed", 0)) + kind * 7919
	var placed := {}  # mesh key -> Array[Transform3D]
	if kind == KIND_COLLIDABLE and not _trees.is_empty():
		_place_trees(key.y, key.z, placed)
		t1 = t0 - Vector2i.ONE  # (none grown here)
	for tz in range(t0.y, t1.y + 1):
		for tx in range(t0.x, t1.x + 1):
			var cx := (tx + 0.5) * tile
			var cz := (tz + 0.5) * tile
			var e := _entry_at(kind, cx, cz)
			if e < 0 or e >= entries.size():
				continue
			var entry: Dictionary = entries[e]
			if bool(entry.get("floats", false)):
				continue  # (on water: its surface's height isn't kept here)
			if _rand(tx, tz, seed, 0) >= float(entry["density"]):
				continue
			var children: Array = entry["children"]
			if children.is_empty():
				continue
			var child: Dictionary = _pick(children, _rand(tx, tz, seed, 1))
			var x := cx + (_rand(tx, tz, seed, 2) - 0.5) * tile * 0.9
			var z := cz + (_rand(tx, tz, seed, 3) - 0.5) * tile * 0.9
			var game := Vector3(-x, 0.0, z)
			if not _clearings.is_empty() and _cleared(game):
				continue
			game.y = float(_terrain.height_at(game.x, game.z))
			var yaw := _rand(tx, tz, seed, 4) * TAU
			var basis := Basis(Vector3.UP, yaw)
			var mesh_key := ""
			if kind <= KIND_NON_COLLIDABLE:
				mesh_key = str(child["model"])
				var s := lerpf(float(child["min_scale"]), float(child["max_scale"]), _rand(tx, tz, seed, 5))
				basis = basis.scaled(Vector3.ONE * s)
			else:
				mesh_key = str(child["texture"])
				var w := lerpf(float(child["min_size"]), float(child["max_size"]), _rand(tx, tz, seed, 5))
				var h := w * float(child.get("aspect", 1.0))
				basis = basis.scaled(Vector3(w, h, w))
			if not placed.has(mesh_key):
				placed[mesh_key] = []
			(placed[mesh_key] as Array).append(Transform3D(basis, game))
	var node := Node3D.new()
	node.name = "Flora_%d_%d_%d" % [key.x, key.y, key.z]
	for mesh_key: String in placed:
		var mesh: Mesh = _model(mesh_key) if kind <= KIND_NON_COLLIDABLE else _card(mesh_key, kind)
		if mesh == null:
			continue
		var transforms: Array = placed[mesh_key]
		var multi := MultiMesh.new()
		multi.transform_format = MultiMesh.TRANSFORM_3D
		multi.mesh = mesh
		multi.instance_count = transforms.size()
		for i in transforms.size():
			multi.set_instance_transform(i, transforms[i])
		var instance := MultiMeshInstance3D.new()
		instance.multimesh = multi
		instance.visibility_range_end = _reach(kind)
		instance.visibility_range_end_margin = _reach(kind) * VIEW_MARGIN
		instance.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
		if kind >= KIND_RADIAL:
			instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		node.add_child(instance)
	add_child(node)
	return node


static func _pick(children: Array, roll: float) -> Dictionary:
	var total := 0.0
	for c: Dictionary in children:
		total += maxf(0.0, float(c.get("weight", 1.0)))
	var at := roll * total
	for c: Dictionary in children:
		at -= maxf(0.0, float(c.get("weight", 1.0)))
		if at < 0.0:
			return c
	return children.back()


# A tile's n-th random number, in [0, 1): the same on every client.
static func _rand(tx: int, tz: int, seed: int, n: int) -> float:
	var h := tx * 73856093 ^ tz * 19349663 ^ seed * 83492791 ^ n * 2654435761
	h = (h ^ (h >> 15)) * 2246822519
	h = (h ^ (h >> 13)) * 3266489917
	h = h ^ (h >> 16)
	return float(h & 0xFFFFFF) / 16777216.0


# A model's mesh: its glTF's (one mesh: swgtool's), leaves drawn both sides.
func _model(file: String) -> Mesh:
	if _models.has(file):
		return _models[file]
	var mesh: Mesh = null
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(_dir + "/" + file, state) == OK:
		var scene := document.generate_scene(state)
		if scene != null:
			var found := scene.find_children("*", "MeshInstance3D", true, false)
			if not found.is_empty():
				mesh = (found[0] as MeshInstance3D).mesh
				for i in mesh.get_surface_count():
					var material := mesh.surface_get_material(i)
					if material is BaseMaterial3D:
						var both := (material as BaseMaterial3D).duplicate() as BaseMaterial3D
						both.cull_mode = BaseMaterial3D.CULL_DISABLED
						mesh.surface_set_material(i, both)
			scene.free()
	else:
		printerr("flora: no model ", _dir, "/", file)
	_models[file] = mesh
	return mesh


# A sprite's crossed cards: two quads a meter wide and high (scaled per
# instance), standing on the ground, its texture cut out by its alpha (a far
# card's faded in by its distance).
func _card(file: String, kind: int) -> Mesh:
	var cache_key := file + ("#far" if kind == KIND_FAR_RADIAL else "")
	if _cards.has(cache_key):
		return _cards[cache_key]
	var texture: Texture2D = null
	var image := Image.load_from_file(_dir + "/" + file)
	if image != null:
		image.generate_mipmaps()
		texture = ImageTexture.create_from_image(image)
	if texture == null:
		_cards[cache_key] = null
		return null
	var material: Material
	if kind == KIND_FAR_RADIAL:
		if _far_card_shader == null:
			_far_card_shader = Shader.new()
			_far_card_shader.code = FAR_CARD_SHADER
		var far := ShaderMaterial.new()
		far.shader = _far_card_shader
		far.set_shader_parameter("albedo_texture", texture)
		far.set_shader_parameter("near", NEAR[kind])
		far.set_shader_parameter("heights", FAR_HEIGHTS)
		far.set_shader_parameter("fade_width", FAR_FADE)
		material = far
	else:
		var standard := StandardMaterial3D.new()
		standard.albedo_texture = texture
		standard.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		standard.alpha_scissor_threshold = 0.5
		standard.cull_mode = BaseMaterial3D.CULL_DISABLED
		standard.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		material = standard
	var surface := SurfaceTool.new()
	surface.begin(Mesh.PRIMITIVE_TRIANGLES)
	for turn in [0.0, PI * 0.5]:
		var across := Vector3(cos(turn), 0, sin(turn)) * 0.5
		var corners := [-across, across, across + Vector3.UP, -across + Vector3.UP]
		var uvs := [Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0)]
		for i in [0, 1, 2, 0, 2, 3]:
			surface.set_normal(Vector3.UP)
			surface.set_uv(uvs[i])
			surface.add_vertex(corners[i])
	surface.set_material(material)
	var mesh := surface.commit()
	_cards[cache_key] = mesh
	return mesh
