extends SceneTree

# A dim room (cantinas/lighting.ini, rendering/room_mood.gd; admin report 401:
# the cantina "really bright in here for a cantina"): Galaxies' three
# cantinas have their even fill turned down and their fittings lit, and the
# bar's lights under the canopy are what lights the main room; a building not
# named there is lit as Galaxies lit it. Needs the imported cities. Run:
#   godot --headless --path game --script res://tests/room_mood_test.gd

const SwgBuilding = preload("res://rendering/swg_building.gd")
const RoomMood = preload("res://rendering/room_mood.gd")
const RoomLights = preload("res://rendering/room_lights.gd")
const TERRAIN := "res://imported_assets/terrain/"
const CANTINAS := ["tatooine_mos_eisley_city/thm_tato_cantina.gltf", "corellia_city/thm_corl_cantina.gltf",
		"naboo_city/thm_nboo_cantina.gltf"]
const OTHER := "tatooine_mos_eisley_city/mun_tato_cloning_s01.gltf"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


func _sidecar(path: String) -> Dictionary:
	return JSON.parse_string(FileAccess.get_file_as_string(path.get_basename() + ".json"))


func _cell(layout: Dictionary, name: String) -> Dictionary:
	for cell: Dictionary in layout["cells"]:
		if str(cell.get("name", "")) == name:
			return cell
	return {}


func _count(cell: Dictionary, kind: String) -> int:
	return (cell["lights"] as Array).filter(func(l: Dictionary) -> bool: return l["kind"] == kind).size()


func _sum(cell: Dictionary, kind: String) -> float:
	var total := 0.0
	for light: Dictionary in cell["lights"]:
		if light["kind"] == kind:
			var c: Array = light["color"]
			total += maxf(float(c[0]), maxf(float(c[1]), float(c[2])))
	return total


# What the main room's cell shader adds up at `at` (building space, facing
# up: a floor), in sRGB as swg_cell.gdshaderinc does.
func _floor_light(cell: Dictionary, at: Vector3) -> float:
	var total := 0.0
	var n := Vector3.UP
	for light: Dictionary in cell["lights"]:
		var c: Array = light["color"]
		var most := maxf(float(c[0]), maxf(float(c[1]), float(c[2])))
		match str(light["kind"]):
			"ambient":
				total += most
			"parallel":
				total += most * maxf(n.dot(-SwgBuilding.vec3(light["direction"])), 0.0)
			"point":
				var to := SwgBuilding.vec3(light["position"]) - at
				var d := to.length()
				var a := SwgBuilding.vec3(light["attenuation"])
				total += most * maxf(n.dot(to / d), 0.0) / maxf(a.x + a.y * d + a.z * d * d, 0.001)
	return total


func _process(_delta: float) -> bool:
	for file: String in CANTINAS:
		var path := TERRAIN + file
		if not FileAccess.file_exists(path):
			_check(false, file + " exported")
			continue
		var raw := _sidecar(path)
		var building := SwgBuilding.load_lit(path)
		root.add_child(building)
		var layout: Dictionary = building.get_meta(SwgBuilding.LAYOUT)
		var main := _cell(layout, "cantina")
		var was := _cell(raw, "cantina")
		_check(not RoomMood.of(path).is_empty(), file + ": has a mood")
		_check(_sum(main, "parallel") < _sum(was, "parallel") * 0.3, file + ": the even fill turned well down")
		_check(_sum(main, "ambient") < _sum(was, "ambient"), file + ": its ambient dimmer")
		# The bar's three lights stay, and the four round fittings on the
		# main room's walls and its four tables' lanterns each light it now.
		_check(_count(main, "point") == _count(was, "point") + 8,
				file + ": the wall fittings and the tables' lanterns lit (%d lights, Galaxies had %d)" % [_count(main, "point"), _count(was, "point")])
		# Under the canopy, by the bar, is much brighter than the west of the
		# room, between the tables; Galaxies had them alike.
		var bar := Vector3(1.7, -0.9, 6.0)
		var far := Vector3(-20.0, -0.9, 1.0)
		_check(_floor_light(main, bar) > 2.0 * _floor_light(main, far),
				file + ": the bar's floor %.2f, the far corner's %.2f" % [_floor_light(main, bar), _floor_light(main, far)])
		_check(_floor_light(was, far) > 0.5 * _floor_light(was, bar), file + ": (Galaxies lit them alike)")
		# Each alcove's red and blue wall lights each get theirs.
		var alcove := _cell(layout, "alcove1")
		_check(_count(alcove, "point") > _count(_cell(raw, "alcove1"), "point") + 4, file + ": the alcove's wall lights lit")
		_check(_count(alcove, "point") <= RoomMood.MAX_POINTS, file + ": within the shader's lights")
		# Halos on the fittings, one draw.
		var halos := building.get_node_or_null(RoomMood.HALOS) as MultiMeshInstance3D
		_check(halos != null and halos.multimesh.instance_count >= 20, file + ": halos hung (%d)"
				% (halos.multimesh.instance_count if halos != null else 0))
		# The canopy's lights glow.
		var glowing := 0
		for material: ShaderMaterial in (building.get_meta(SwgBuilding.SURFACES) as Array)[
				(building.get_meta(SwgBuilding.ROOM_CELLS) as Array).find((layout["cells"] as Array).find(main))]:
			if float(material.get_shader_parameter("glow") if material.get_shader_parameter("glow") != null else 0.0) > 0.0:
				glowing += 1
		_check(glowing >= 2, file + ": the canopy's lights and panels glow (%d)" % glowing)
		# People in the main room are lit by the same lights: an omni a point.
		var room := (building.get_meta(SwgBuilding.ROOM_CELLS) as Array).find((layout["cells"] as Array).find(main))
		var rig := RoomLights.make_rig((building.get_meta(SwgBuilding.ROOMS) as Array)[room],
				(building.get_meta(SwgBuilding.ROOM_LIGHTS) as Array)[room])
		var omnis := rig.get_children().filter(func(n: Node) -> bool: return n is OmniLight3D).size()
		_check(omnis == _count(main, "point"), file + ": its people lit by them too (%d omnis)" % omnis)
		# A little more ambient on them than on the walls: a face turned
		# from the lamps isn't black.
		var fill := 0.0
		for light: Dictionary in main["lights"]:
			if light["kind"] == "ambient" and light.has(RoomMood.PEOPLE):
				fill = float(light[RoomMood.PEOPLE][2]) / maxf(float(light["color"][2]), 0.0001)
		_check(fill > 1.5, file + ": people's ambient above the walls' (x%.1f)" % fill)
		rig.free()
		building.queue_free()

	# The hotels, the Lucky Despot and the military outposts' mess: the even
	# fill down, lights and halos at their fittings, and the main light where it
	# should be: [building, room, by its lamps, far from them].
	for venue: Array in [
			["tatooine_city/mun_tato_hotel_s01.gltf", "r6", Vector3(20.5, 1.6, 9.0), Vector3(17.0, 1.0, -5.0)],
			["corellia_city/mun_corl_hotel_s01.gltf", "r6", Vector3(20.5, 1.6, 9.0), Vector3(17.0, 1.0, -5.0)],
			["naboo_city/mun_nboo_hotel_s01.gltf", "r5", Vector3(-23.0, 1.283, -5.0), Vector3(-20.0, 1.283, 12.5)],
			["tatooine_city/thm_tato_lucky_despot.gltf", "cafe", Vector3(14.0, 7.01, 0.0), Vector3(1.0, 7.01, 9.0)],
			["dantooine_city/mun_all_military_storage_shed_impl_s01.gltf", "room2", Vector3.ZERO, Vector3.ZERO]]:
		var file: String = venue[0]
		var path := TERRAIN + file
		if not FileAccess.file_exists(path):
			_check(false, file + " exported")
			continue
		var raw := _sidecar(path)
		var building := SwgBuilding.load_lit(path)
		root.add_child(building)
		var layout: Dictionary = building.get_meta(SwgBuilding.LAYOUT)
		var room := _cell(layout, venue[1])
		var was := _cell(raw, venue[1])
		_check(_sum(room, "parallel") < _sum(was, "parallel") * 0.4, file + ": the even fill turned down")
		_check(_count(room, "point") > _count(was, "point"), file + ": its fittings give light (%d lights, Galaxies had %d)"
				% [_count(room, "point"), _count(was, "point")])
		if venue[2] != venue[3]:
			_check(_floor_light(room, venue[2]) > 1.3 * _floor_light(room, venue[3]), file + ": by its lamps %.2f, away %.2f"
					% [_floor_light(room, venue[2]), _floor_light(room, venue[3])])
		for cell: Dictionary in layout["cells"]:
			_check(_count(cell, "point") <= RoomMood.MAX_POINTS, "%s: %s within the shader's lights" % [file, cell.get("name", "")])
		var halos := building.get_node_or_null(RoomMood.HALOS) as MultiMeshInstance3D
		_check(halos != null and halos.multimesh.instance_count >= 6, file + ": halos hung (%d)"
				% (halos.multimesh.instance_count if halos != null else 0))
		building.queue_free()

	# Another building is lit as Galaxies lit it.
	var other_path := TERRAIN + OTHER
	var other := SwgBuilding.load_lit(other_path)
	var other_raw := _sidecar(other_path)
	var same := true
	var other_layout: Dictionary = other.get_meta(SwgBuilding.LAYOUT)
	for i in (other_raw["cells"] as Array).size():
		same = same and str(other_raw["cells"][i]["lights"]) == str(other_layout["cells"][i]["lights"])
	_check(RoomMood.of(other_path).is_empty() and same, "the cloning centre lit as Galaxies lit it")
	_check(other.get_node_or_null(RoomMood.HALOS) == null, "and no halos there")
	other.free()

	print("room_mood_test: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
