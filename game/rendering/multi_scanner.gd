# Unified Multi-Scanner (docs/PROFESSIONS.md):
# Projects 3D holographic terrain contour lines and directional peak pings
# in-world without opening a modal survey window.
class_name MultiScanner3D
extends Node3D

const MODES := ["mineral", "chemical", "gas", "flora", "water", "energy"]
const MODE_LABELS := {
	"mineral": "Mineral",
	"chemical": "Chemical",
	"gas": "Gas",
	"flora": "Flora",
	"water": "Water",
	"energy": "Energy",
}
const SCAN_RADIUS := 48.0
const GRID_N := 17
# The grid's shading by worked-out ground (ground_color).
const FRESH_COLOR := Color(0.3, 1.0, 0.4)
const TIRED_COLOR := Color(1.0, 0.85, 0.2)
const SPENT_COLOR := Color(1.0, 0.25, 0.15)

var active := false
var mode_index := 0
var extract_cooldown := 0.0
var last_scan: Dictionary = {}

var _mesh_instance: MeshInstance3D
var _mesh: ImmediateMesh
var _mat: StandardMaterial3D
var _rescan_timer := 0.0
var _last_pos := Vector3(1e9, 0, 1e9)
var _last_mode := ""
var _spawns: Array = []  # the mode's (spawns_of), at the last scan
# The resource pinned in each mode (its id): the scanner reads that one, its
# peak is that one's nearest, and [E] takes it. None: the best of the mode
# where you stand. A generator's can be pinned to find a spot for one.
var pinned := {}
# What recipes take each class as (docs/MATERIALS.md): class id -> "Copper /
# Non-Ferrous Metal / Metal", from the crafting store (type_line).
var _type_lines := {}
# The ground the last extraction worked out (the server's player status):
# where, and how far from there the next must be for this mode (0: none).
var _site := Vector2.ZERO
var _spacing := 0.0
# The grid's points too near buildings to extract (client.no_extract_grid,
# row by row as the scan's grid): 1 where so. Empty: none known.
var _blocked := PackedByteArray()


func _init() -> void:
	_mesh = ImmediateMesh.new()
	_mat = StandardMaterial3D.new()
	_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	_mat.vertex_color_use_as_albedo = true
	_mat.no_depth_test = false
	_mesh_instance = MeshInstance3D.new()
	_mesh_instance.mesh = _mesh
	_mesh_instance.material_override = _mat
	_mesh_instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(_mesh_instance)


func current_mode() -> String:
	return MODES[posmod(mode_index, MODES.size())]


func current_mode_label() -> String:
	return str(MODE_LABELS.get(current_mode(), "Mineral"))


func toggle() -> bool:
	active = not active
	_mesh_instance.visible = active
	if active:
		_rescan_timer = 0.0
	else:
		last_scan = {}
		_mesh.clear_surfaces()
	return active


func cycle(step: int) -> void:
	mode_index = posmod(mode_index + step, MODES.size())
	_rescan_timer = 0.0


# The mode's pinned resource's id ("": none, the best here).
func pinned_id() -> String:
	return str(pinned.get(current_mode(), ""))


# What recipes take a spawn as: "Copper / Non-Ferrous Metal / Metal" ("" without a store).
func type_line(store: Object, r: Dictionary) -> String:
	if store == null or not store.has_method("resource_type_line"):
		return ""
	var key := str(r.get("class_id", r.get("id", "")))
	if not _type_lines.has(key):
		_type_lines[key] = str(store.resource_type_line(r))
	return _type_lines[key]


# Pins the mode's next resource (spawns_of's order, as the list shows them),
# past the last back to none. Returns the one pinned ({}: none).
func cycle_pin(client: Object) -> Dictionary:
	var spawns := spawns_of(client, current_mode())
	var at := -1
	for i in spawns.size():
		if str((spawns[i] as Dictionary).get("id", "")) == pinned_id():
			at = i
	_rescan_timer = 0.0
	if at + 1 >= spawns.size():
		pinned.erase(current_mode())
		return {}
	var next: Dictionary = spawns[at + 1]
	pinned[current_mode()] = str(next.get("id", ""))
	return next


# The planet's resources (docs/HOUSING.md, Part 3: its spawns, as the
# server tells of them) scanned where you stand, and those of the mode listed
# best first, each with what recipes take it as ("type_line"; `store`: the
# crafting store, null in a test without one).
# `status`: the player status (get_player_status), for the worked-out ground.
func update_scanner(client: Object, store: Object, player_pos: Vector3, delta: float,
		status: Dictionary = {}) -> Dictionary:
	extract_cooldown = maxf(0.0, extract_cooldown - delta)
	if not active or client == null:
		return {}
	_rescan_timer -= delta
	var mode := current_mode()
	_site = Vector2(float(status.get("extract_site_x", 0.0)), float(status.get("extract_site_z", 0.0)))
	_spacing = float(status.get("forage_spacing" if mode == "flora" else "extract_spacing", 0.0))
	if _rescan_timer <= 0.0 or mode != _last_mode or player_pos.distance_to(_last_pos) > 3.0:
		_rescan_timer = 0.35
		_last_pos = player_pos
		_last_mode = mode
		# (A pinned spawn that ended is let go.)
		_spawns = spawns_of(client, mode)
		for r: Dictionary in _spawns:
			r["type_line"] = type_line(store, r)
		if pinned_id() != "" and not _spawns.any(func(r: Dictionary) -> bool: return str(r.get("id", "")) == pinned_id()):
			pinned.erase(mode)
		last_scan = client.scan_terrain(mode, player_pos.x, player_pos.z, SCAN_RADIUS, GRID_N, pinned_id())
		_blocked = PackedByteArray()
		var step := float(last_scan.get("step", 0.0))
		var gn := int(last_scan.get("grid_n", 0))
		if step > 0.0 and gn > 1 and client.has_method("no_extract_grid"):
			_blocked = client.no_extract_grid(player_pos.x - SCAN_RADIUS, player_pos.z - SCAN_RADIUS, step, gn)
		_rebuild_mesh(client, player_pos, last_scan, mode)
	if last_scan.is_empty():
		return {}
	var peak := Vector2(float(last_scan.get("peak_x", player_pos.x)), float(last_scan.get("peak_z", player_pos.z)))
	var dist := Vector2(player_pos.x, player_pos.z).distance_to(peak)
	var conc := float(last_scan.get("concentration", 0.0))
	var scan_n := int(last_scan.get("grid_n", 0))
	var mid := scan_n >> 1
	# The read one's most specific type ("Copper"), for the header.
	var read_type := ""
	for r: Dictionary in _spawns:
		if str(r.get("id", "")) == str(last_scan.get("resource_id", "")):
			read_type = str(r.get("type_line", "")).get_slice(" / ", 0)
	return {
		"mode": mode,
		"mode_label": current_mode_label(),
		"resource_name": str(last_scan.get("resource_name", "")),
		"resource_type": read_type,
		"pinned_id": pinned_id(),
		"concentration": conc,
		"concentration_pct": roundi(conc * 100.0),
		"peak_distance": roundi(dist),
		"cooldown": extract_cooldown,
		"spawns": _spawns,
		# Metres still to go before this spot can be extracted again; 0: it can.
		"worked_out_m": worked_out_meters(Vector2(player_pos.x, player_pos.z)),
		# Too near buildings to extract here (the grid's middle: where you stood at the scan).
		"near_buildings": _blocked_at(mid, mid, scan_n),
	}


func _blocked_at(gx: int, gz: int, n: int) -> bool:
	var idx := gz * n + gx
	return idx >= 0 and idx < _blocked.size() and _blocked[idx] != 0


# How far still to go from `at` before the ground is fresh (m; 0: it is).
func worked_out_meters(at: Vector2) -> int:
	if _spacing <= 0.0:
		return 0
	var apart := at.distance_to(_site)
	return 0 if apart >= _spacing else maxi(1, ceili(_spacing - apart))


# How spent the ground at `at` is, as the grid shows it: green where it can be
# extracted, through yellow, to red at the last site. The server's rule is a
# hard edge at the spacing; the grid eases toward it so it reads at a glance.
# (Ground too near buildings is red too: _rebuild_mesh.)
func ground_color(at: Vector2) -> Color:
	if _spacing <= 0.0:
		return FRESH_COLOR
	var t := clampf(at.distance_to(_site) / _spacing, 0.0, 1.0)
	if t < 0.5:
		return SPENT_COLOR.lerp(TIRED_COLOR, t / 0.5)
	return TIRED_COLOR.lerp(FRESH_COLOR, (t - 0.5) / 0.5)


# The planet's resources of a mode, best quality first.
static func spawns_of(client: Object, mode: String) -> Array:
	var out: Array = []
	for r: Dictionary in client.get_planet_resources():
		if str(r.get("category", "")) == mode:
			out.append(r)
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return int(a["stats"].get("quality", 0)) > int(b["stats"].get("quality", 0)))
	return out


func _rebuild_mesh(client: Object, origin: Vector3, scan: Dictionary, _mode: String) -> void:
	_mesh.clear_surfaces()
	var grid: PackedFloat32Array = scan.get("grid", PackedFloat32Array())
	var n := int(scan.get("grid_n", 0))
	var step := float(scan.get("step", 0.0))
	if n < 2 or grid.size() < n * n or step <= 0.0:
		return
	_mesh.surface_begin(Mesh.PRIMITIVE_LINES)
	var min_x := origin.x - SCAN_RADIUS
	var min_z := origin.z - SCAN_RADIUS
	# Each point once: where it lies on the ground, and its colour: how spent
	# the ground is there (ground_color), as bright as the concentration.
	var points := PackedVector3Array()
	var colors := PackedColorArray()
	points.resize(n * n)
	colors.resize(n * n)
	for gz in n:
		for gx in n:
			var idx := gz * n + gx
			var wx := min_x + gx * step
			var wz := min_z + gz * step
			points[idx] = Vector3(wx, client.get_ground_height(wx, wz, origin.y + 8.0) + 0.28, wz)
			var col := SPENT_COLOR if _blocked_at(gx, gz, n) else ground_color(Vector2(wx, wz))
			col.a = clampf(0.18 + float(grid[idx]) * 0.72, 0.12, 0.9)
			colors[idx] = col
	# Holographic contour grid draped over terrain heights, its colours
	# blended along each line.
	for gz in n:
		for gx in n:
			var idx := gz * n + gx
			if gx + 1 < n:
				_add_line(points[idx], colors[idx], points[idx + 1], colors[idx + 1])
			if gz + 1 < n:
				_add_line(points[idx], colors[idx], points[idx + n], colors[idx + n])
			# Vertical concentration ping on rich cells
			var c := float(grid[idx])
			if c >= 0.55:
				var h := (c - 0.50) * 4.2
				var ping := Color(1.0, 0.95, 0.5, 0.85)
				_add_line(points[idx], ping, points[idx] + Vector3(0, h, 0), ping)

	# The worked-out ground's edge, where it turns fresh: a ring on the ground.
	if _spacing > 0.0 and Vector2(origin.x, origin.z).distance_to(_site) < SCAN_RADIUS + _spacing:
		var ring := Color(FRESH_COLOR.r, FRESH_COLOR.g, FRESH_COLOR.b, 0.75)
		var segs := 48
		var prev := Vector3.ZERO
		for i in segs + 1:
			var a := TAU * float(i) / float(segs)
			var rx := _site.x + cos(a) * _spacing
			var rz := _site.y + sin(a) * _spacing
			var p := Vector3(rx, client.get_ground_height(rx, rz, origin.y + 8.0) + 0.32, rz)
			if i > 0:
				_add_line(prev, ring, p, ring)
			prev = p

	# Directional ping ray from player toward the resource peak
	var px := float(scan.get("peak_x", origin.x))
	var pz := float(scan.get("peak_z", origin.z))
	var dir := Vector2(px - origin.x, pz - origin.z)
	if dir.length() > 2.0:
		var dn := dir.normalized()
		var start_p := Vector3(origin.x + dn.x * 1.5, origin.y + 0.55, origin.z + dn.y * 1.5)
		var end_p := Vector3(origin.x + dn.x * minf(12.0, dir.length()), origin.y + 0.55,
				origin.z + dn.y * minf(12.0, dir.length()))
		_add_line(start_p, Color(1.0, 0.9, 0.3, 0.95), end_p, Color(1.0, 0.9, 0.3, 0.95))
	_mesh.surface_end()


func _add_line(a: Vector3, col_a: Color, b: Vector3, col_b: Color) -> void:
	_mesh.surface_set_color(col_a)
	_mesh.surface_add_vertex(a)
	_mesh.surface_set_color(col_b)
	_mesh.surface_add_vertex(b)
