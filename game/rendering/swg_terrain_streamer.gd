# Streams baked SWG terrain in 512 m chunks around the player with 5 distance LODs
# and skirts to prevent cracks between neighboring LOD levels.
class_name SwgTerrainStreamer
extends Node3D

const TerrainTool = preload("res://tools/render_terrain.gd")
const ViewDistance = preload("res://rendering/view_distance.gd")

const CHUNK_CELLS := 128
const HYSTERESIS := 64.0
const UNLOAD_DISTANCE := 14500.0
const RECHECK_DISTANCE := 8.0  # m the focus moves before the chunks are looked through again (well inside HYSTERESIS)

# Each LOD: [max_distance, step, skirt_depth]. The max distances but the
# last stretch with the player's View Distance (_bands), so a strong machine
# keeps the hills' detail further out; the last stays where chunks unload.
const LOD_LEVELS := [
	[750.0, 1, 4.0],
	[1800.0, 2, 10.0],
	[4000.0, 4, 22.0],
	[8500.0, 8, 44.0],
	[14500.0, 16, 80.0],
]

var _terrain: Object
var _bands := _lod_bands(ViewDistance.scale)  # each LOD's max distance here (held for the planet)
var _material: Material
var _samples := 0
var _spacing := 4.0
var _origin := Vector2.ZERO
var _grid_chunks := 0
var _chunks := {}  # Vector2i -> {"node": MeshInstance3D, "lod": int, "center": Vector2}
var _last_focus := Vector2(INF, INF)
var _settled := false  # nothing left to build for where the focus last was
var _pending: Array = []  # chunks still to build for there, farthest first (built from the back): {key, lod, center, dist}
# Bug report 99: flying, every chunk was looked through every frame (a
# thousand, each 8 m flown). The focus's path is summed (_odometer); a chunk
# looked at that stays at its detail is looked at again only once the focus
# has gone as far as it then was from the nearest distance its detail would
# change at (_recheck, by chunk index: the same answers, a fraction of the
# looking). Its center's kept (_centers).
var _odometer := 0.0
var _odometer_at := Vector2(INF, INF)
var _recheck := PackedFloat64Array()
var _centers := PackedVector2Array()
var _next_recheck := -INF  # the soonest of _recheck (-INF: one's due now)


func setup(bake_prefix: String, meta: Dictionary) -> bool:
	if not ClassDB.class_exists("SwbfoTerrain"):
		printerr("SwbfoTerrain GDExtension class not registered")
		return false
	_terrain = ClassDB.instantiate("SwbfoTerrain")
	if _terrain.load_bake(ProjectSettings.globalize_path("res://" + bake_prefix) if not bake_prefix.is_absolute_path() else bake_prefix) != OK:
		return false
	_samples = int(_terrain.get_samples())
	_spacing = float(_terrain.get_spacing())
	_origin = _terrain.get_origin()
	_grid_chunks = (_samples - 1 + CHUNK_CELLS - 1) / CHUNK_CELLS
	_centers.resize(_grid_chunks * _grid_chunks)
	for cz in _grid_chunks:
		for cx in _grid_chunks:
			_centers[cz * _grid_chunks + cx] = _chunk_center(cx, cz)
	_recheck.resize(_grid_chunks * _grid_chunks)
	_recheck.fill(-INF)
	_next_recheck = -INF
	_odometer_at = Vector2(INF, INF)
	_material = TerrainTool.build_material(bake_prefix, meta)
	return true


func get_terrain() -> Object:
	return _terrain


func get_material() -> Material:
	return _material


func active_chunk_count() -> int:
	return _chunks.size()


# Every chunk is at the detail its distance from the focus wants.
func is_settled() -> bool:
	return _settled


func lod_counts() -> Dictionary:
	var counts := {}
	for entry: Dictionary in _chunks.values():
		var lod := int(entry["lod"])
		counts[lod] = int(counts.get(lod, 0)) + 1
	return counts


func warm_around(focus: Vector3) -> void:
	if _terrain == null:
		return
	var focus_xz := Vector2(focus.x, focus.z)
	_last_focus = Vector2(INF, INF)  # (the next update_focus queues the rest)
	for cz in _grid_chunks:
		for cx in _grid_chunks:
			var key := Vector2i(cx, cz)
			var center := _chunk_center(cx, cz)
			var dist := focus_xz.distance_to(center)
			var lod := _target_lod(dist, -1)
			if lod == 0 or lod == 1:
				_build_chunk(key, lod, center)


func update_focus(focus: Vector3, max_builds := 8) -> void:
	if _terrain == null:
		return
	var focus_xz := Vector2(focus.x, focus.z)
	# The focus hasn't moved to speak of: the chunks aren't looked through
	# again (a planet is a thousand chunks, and this is asked every frame);
	# those still queued for where it was stream in.
	if _last_focus.x != INF and focus_xz.distance_to(_last_focus) < RECHECK_DISTANCE:
		_build_pending(max_builds)
		return
	_last_focus = focus_xz
	if _odometer_at.x != INF:
		_odometer += focus_xz.distance_to(_odometer_at)
	_odometer_at = focus_xz
	if _odometer < _next_recheck:
		_build_pending(max_builds)
		return  # (none could want another detail: nothing pending, none near a change)

	_pending.clear()
	var soonest := INF
	for i in _centers.size():
		if _recheck[i] > _odometer:
			soonest = minf(soonest, _recheck[i])
			continue
		var key := Vector2i(i % _grid_chunks, i / _grid_chunks)
		var center := _centers[i]
		var dist := focus_xz.distance_to(center)
		var cur_lod := int(_chunks[key]["lod"]) if _chunks.has(key) else -1
		if cur_lod >= 0 and dist > UNLOAD_DISTANCE + HYSTERESIS:
			var node: MeshInstance3D = _chunks[key]["node"]
			if is_instance_valid(node):
				node.queue_free()
			_chunks.erase(key)
			cur_lod = -1
		var want_lod := _target_lod(dist, cur_lod)
		if want_lod >= 0 and want_lod != cur_lod:
			_pending.append({"key": key, "lod": want_lod, "center": center, "dist": dist})
			_recheck[i] = -INF
			soonest = -INF
		else:
			_recheck[i] = _odometer + _slack(dist, cur_lod)
			soonest = minf(soonest, _recheck[i])
	_next_recheck = soonest
	# (Farthest first in the array: built from its back.)
	_pending.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return float(a["dist"]) > float(b["dist"]))
	_build_pending(max_builds)


func _build_pending(max_builds: int) -> void:
	var built := 0
	while built < max_builds and not _pending.is_empty():
		var item: Dictionary = _pending.pop_back()
		_build_chunk(item["key"], int(item["lod"]), item["center"])
		built += 1
	_settled = _pending.is_empty()


# Player structures' flattened ground (SwbfoClient.get_terrain_patches):
# the terrain takes them, and the chunks where it changed are built again at
# the detail they have. Returns the game-space area changed (Rect2 of x, z;
# empty if nothing did).
func apply_patches(patches: Array) -> Rect2:
	if _terrain == null:
		return Rect2()
	var area: Dictionary = _terrain.set_patches(patches)
	if area.is_empty():
		return Rect2()
	var lo := Vector2(float(area["min_x"]), float(area["min_z"]))
	var hi := Vector2(float(area["max_x"]), float(area["max_z"]))
	# Columns run along game -x; a chunk's edge samples are its neighbour's too.
	var c0 := floori((-hi.x - _origin.x) / _spacing) - 1
	var c1 := ceili((-lo.x - _origin.x) / _spacing) + 1
	var r0 := floori((lo.y - _origin.y) / _spacing) - 1
	var r1 := ceili((hi.y - _origin.y) / _spacing) + 1
	for key: Vector2i in _chunks.keys():
		var k0 := key * CHUNK_CELLS
		if k0.x > c1 or k0.x + CHUNK_CELLS < c0 or k0.y > r1 or k0.y + CHUNK_CELLS < r0:
			continue
		var entry: Dictionary = _chunks[key]
		_build_chunk(key, int(entry["lod"]), entry["center"])
	return Rect2(lo, hi - lo)


func _chunk_center(cx: int, cz: int) -> Vector2:
	var c0 := cx * CHUNK_CELLS
	var r0 := cz * CHUNK_CELLS
	var c1 := mini(_samples - 1, c0 + CHUNK_CELLS)
	var r1 := mini(_samples - 1, r0 + CHUNK_CELLS)
	var mid_c := (c0 + c1) * 0.5
	var mid_r := (r0 + r1) * 0.5
	return Vector2(-(_origin.x + mid_c * _spacing), _origin.y + mid_r * _spacing)


# How much `dist` can change before _target_lod(dist, lod) isn't `lod` (a
# little less, for the sums' rounding).
func _slack(dist: float, lod: int) -> float:
	var lo := UNLOAD_DISTANCE
	var hi := INF
	if lod >= 0:
		lo = _bands[lod - 1] - HYSTERESIS if lod > 0 else -INF
		hi = _bands[lod] + HYSTERESIS
	return maxf(0.0, minf(dist - lo, hi - dist) - 0.01)


# LOD_LEVELS' max distances at a View Distance: each but the last times
# `scale`, kept a band's width (4 HYSTERESIS) inside the next.
static func _lod_bands(scale: float) -> PackedFloat64Array:
	var bands := PackedFloat64Array()
	var last := LOD_LEVELS.size() - 1
	for lod in LOD_LEVELS.size():
		bands.append(float(LOD_LEVELS[lod][0]))
	for lod in range(last - 1, -1, -1):
		bands[lod] = minf(bands[lod] * scale, bands[lod + 1] - 4.0 * HYSTERESIS)
	return bands


func _target_lod(dist: float, current_lod: int) -> int:
	if dist > UNLOAD_DISTANCE + (HYSTERESIS if current_lod >= 0 else 0.0):
		return -1
	for lod in LOD_LEVELS.size():
		var threshold := _bands[lod]
		if current_lod >= 0:
			if current_lod == lod:
				if dist <= threshold + HYSTERESIS:
					return lod
				continue  # (past its band, however far: a coarser one below)
			if current_lod > lod and dist <= threshold - HYSTERESIS:
				return lod
			if current_lod < lod and dist <= threshold:
				return lod
		else:
			if dist <= threshold:
				return lod
	return LOD_LEVELS.size() - 1


func _build_chunk(key: Vector2i, lod: int, center: Vector2) -> void:
	var spec: Array = LOD_LEVELS[lod]
	var step := int(spec[1])
	var skirt := float(spec[2])
	var c0 := key.x * CHUNK_CELLS
	var r0 := key.y * CHUNK_CELLS
	var mesh: ArrayMesh = _terrain.build_chunk(c0, r0, CHUNK_CELLS, step, skirt)
	if mesh == null:
		return
	var index := key.y * _grid_chunks + key.x
	if index >= 0 and index < _recheck.size() and (not _chunks.has(key) or int(_chunks[key]["lod"]) != lod):
		_recheck[index] = -INF  # (its detail changed: looked at again next time)
		_next_recheck = -INF
	if _chunks.has(key):
		var entry: Dictionary = _chunks[key]
		var node: MeshInstance3D = entry["node"]
		node.mesh = mesh
		entry["lod"] = lod
	else:
		var node := MeshInstance3D.new()
		node.name = "Chunk_%d_%d" % [key.x, key.y]
		node.mesh = mesh
		node.material_override = _material
		add_child(node)
		_chunks[key] = {"node": node, "lod": lod, "center": center}
