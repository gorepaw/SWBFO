# Stage 12: what specialists put in the field, drawn from each snapshot's
# field state (SwbfoClient.get_field()): marks over spotted enemies (red),
# tracked creatures (yellow) and bounty marks (orange), each one of
# Battlefront's objective chevrons, seen through walls; deployables (sensors,
# traps, bacta dispensers, holo-emitters, spawn beacons, camps) with their
# reach; bio clouds, smoke and incoming strikes; performers and holo flair;
# your side's cloaked soldiers, faint. Placeholder art (ASSUMPTION: Battlefront
# has no such props; these stand in until Galaxies' are exported).
class_name FieldEffects
extends RefCounted

const MARK_COLORS := [Color(1.0, 0.25, 0.2), Color(1.0, 0.85, 0.2), Color(1.0, 0.5, 0.1)]
const DEPLOY_COLORS := {
	"heal_aura": Color(0.3, 1.0, 0.5),
	"buff_aura": Color(0.9, 0.6, 1.0),
	"sensor": Color(0.4, 0.8, 1.0),
	"trap": Color(1.0, 0.45, 0.2),
	"spawn_beacon": Color(0.3, 0.6, 1.0),
	"camp": Color(1.0, 0.85, 0.4),
	"rest": Color(0.6, 1.0, 0.7),
	"barricade": Color(0.75, 0.75, 0.85),
}
const DEPLOY_NAMES := {
	"heal_aura": "Bacta Dispenser", "buff_aura": "Holo-Emitter", "sensor": "Sensor",
	"trap": "Trap", "spawn_beacon": "Squad Beacon", "camp": "Field Camp",
	"rest": "Rest Spot", "barricade": "Field Barricade",
}
# Deployables drawn in Galaxies' own props (game/structures/field_kits.ini,
# exported as decor: DecorView.make_piece) rather than a post: [piece, where
# from its middle (y: over the ground there), yaw]. The chairs face +z.
const DecorView = preload("res://rendering/decor_view.gd")
# Marks and labels are drawn over the world on TeamTags.LAYER's render layer
# (hidden by F10, left out of the map's overhead pictures).
const OVERLAY_LAYER := 2  # (team_tags.gd's LAYER)
const TeamTags = preload("res://rendering/team_tags.gd")  # (fit_marker: a mark's size through a scope)
const OverheadStack = preload("res://rendering/overhead_stack.gd")  # marks and tags over heads (bug report 232)
const MARK_BOB := 0.12  # a mark's bob: this share of its height up off what's under it
const MARK_PIXEL_SIZE := 0.0012   # a mark's chevron, unzoomed (as the hub's over creatures)
const LABEL_PIXEL_SIZE := 0.0009  # a label's (and a mark's "v" without Battlefront's art)
const KIT_PIECES := {
	"rest": [["fieldkit_camp_crate_s1", Vector3.ZERO, 0.0],
			["fieldkit_camp_chair_s2", Vector3(0, 0, -0.95), 0.0],
			["fieldkit_camp_chair_s2", Vector3(0, 0, 0.95), PI],
			["fieldkit_camp_lantern_s2", Vector3(0.2, 0.41, 0.02), 0.4]],  # on the crate (0.41 m tall)
}
const KIT_LIGHTS := {"rest": [Vector3(0.2, 0.75, 0.02), Color(1.0, 0.82, 0.55), 7.0]}  # [where, color, range]
# A deployable's reach: motes rising off the ground along its edge, its
# kind's color (DEPLOY_COLORS), the ground followed round it.
const REACH_POINTS := 96      # where along the edge they rise from
const REACH_PER_METER := 2.4  # motes alive per meter of edge
const REACH_LIFETIME := 2.6   # s
const REACH_RISE := 0.35      # m/s
const HAZARD_COLORS := {
	"bio": Color(0.35, 0.9, 0.2, 0.28),
	"smoke": Color(0.6, 0.62, 0.65, 0.75),
	"strike": Color(1.0, 0.2, 0.1, 0.25),
	"electro": Color(0.4, 0.6, 1.0, 0.3),
	# Bosses' fields (docs/DUNGEONS.md, E3): flat circles on the ground.
	"zone_fire": Color(1.0, 0.45, 0.1, 0.35),
	"zone_storm": Color(0.55, 0.35, 1.0, 0.35),
	"zone_gas": Color(0.5, 0.2, 0.7, 0.35),
	"zone_green": Color(0.3, 1.0, 0.35, 0.35),
}

var _root: Node3D
var _marks := {}        # entity -> Sprite3D (a chevron) or, without Battlefront's art, Label3D
# One of Battlefront's objective chevrons (hud_objective_icon's top one), set
# by whoever has the art; null: a "v".
var chevron: Texture2D
# Battlefront's small game font (BF2Art.godot_font), for the names over
# deployables still drawn as posts; null: Godot's.
var font: Font
var _deployables := {}  # id -> Node3D
var _mote: Texture2D    # a soft dot (the reach's motes), made once
var _hazards := {}      # key -> Node3D: Battlefront's effects for it (else a shape)
# Hazards in Battlefront's own effects (exported: game/imported_assets/
# effects), when the game's effects player is there (the session's
# _effects): smoke screens its smoke plumes over their ground, bio clouds
# its radiation bursts, electrified ground its EMP bursts, an incoming
# strike its grenade's red flare blinking where it'll land. Without it (a
# test's bare scene), shapes.
const HAZARD_SMOKE := "com_sfx_smokeplume"
const HAZARD_BURSTS := {"bio": ["com_sfx_weap_rad_exp_md", 0.45], "electro": ["com_sfx_weap_emp_exp_sm", 0.25],
		"strike": ["com_sfx_weap_grenade_red", 0.5]}  # kind -> [effect, seconds between bursts]
var _tags := {}         # "flair:<entity>" / "cloak:<entity>" / "pet:<entity>" -> Label3D
var _auras := {}        # performer entity -> Node3D: Galaxies' stage effects over their audience
# A performance, in Galaxies' own entertainer effects (swgtool
# export-particles: game/imported_assets/effects/swg_entertainer): the
# colored lights' flashing bulbs over the ground its audience is reached
# within, and on the performer a dancer's colored lights or a musician's
# dazzle.
const ENTERTAINER_EFFECTS := "res://imported_assets/effects/swg_entertainer/"
const AUDIENCE_LIGHTS := "pt_entertainer_colorlights_a1.json"
const LIGHTS_HEIGHT := 0.9  # m over the ground (their 2 m flashes half under it, lower)
const PERFORMER_EFFECTS := {"dance": "pt_entertainer_colorlights.json", "music": "pt_entertainer_dazzle_a1.json"}
# And a pool of light round the performer, in those effects' colors (they're
# sprites, which light nothing): on the floor and whoever's near,
# small enough that a dim cantina stays dim past it. A dancer's goes slowly
# from color to color; a musician's glimmers. A flourish (FLOURISH) is a
# pulse of it. Performers near each other share the light out, so a full
# stage has more colors, not a washed-out room.
# It shines down from over them: a light beside them lit the ceiling most.
const POOL_HEIGHT := 3.8     # m over their feet (no shadows: a low ceiling's no matter)
const POOL_RANGE := 7.0      # m
const POOL_ANGLE := 52.0     # degrees to its edge, 4.9 m out on the floor
const POOL_ENERGY := 5.0
const POOL_STEP := 1.6       # s from one color to the next
const POOL_TOGETHER := 6.0   # m: performers this near share
const POOL_COLORS := {
	"dance": [Color(1.0, 0.35, 0.35), Color(0.4, 0.6, 1.0), Color(1.0, 0.4, 0.85), Color(0.4, 1.0, 0.75), Color(1.0, 0.85, 0.4)],
	"music": [Color(1.0, 0.86, 0.6), Color(1.0, 0.62, 0.5), Color(0.86, 0.6, 1.0)],
}
const FLOURISH := "ent_flourish"
const FLOURISH_ENERGY := 2.0  # times brighter on top, at its start
const FLOURISH_TIME := 1.4    # s it takes to settle
const RoomLights = preload("res://rendering/room_lights.gd")
const SwgParticles = preload("res://rendering/swg_particles.gd")
# A Musician's song (their choice: /startmusic, core/performance.h), heard
# from them: Galaxies' sample of that song's part for their instrument
# (game/audio/swg_audio_files.txt; instruments.ini's Part), looping. Every
# part of a song is one length and each plays at the wall clock's place in
# it (as the sky's time of day: lighting.gd), so musicians near each other
# play together, on every client.
const Soldier = preload("res://rendering/soldier.gd")
const SONG_DIR := "res://imported_assets/audio/swg/"
const SONG_DB := -6.0
const SONG_UNIT := 6.0       # m: heard at full volume within (AudioStreamPlayer3D.unit_size)
const SONG_REACH := 60.0     # m: not heard past
var _songs := {}             # performer entity -> AudioStreamPlayer3D
var _song_streams := {}      # file -> AudioStreamWAV (or null: not extracted)
var _time := 0.0


func _init(root: Node3D) -> void:
	_root = root


func _label(text_value: String, color: Color, size := 48) -> Label3D:
	var label := Label3D.new()
	label.text = text_value
	label.modulate = color
	label.font_size = size
	label.outline_size = 8
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.fixed_size = true
	label.pixel_size = LABEL_PIXEL_SIZE
	label.layers = OVERLAY_LAYER
	_root.add_child(label)
	return label


# A mark: one chevron, as the hub's over creatures, but seen through walls.
func _mark_node() -> Node3D:
	if chevron == null:
		return _label("v", Color.WHITE, 64)
	var sprite := Sprite3D.new()
	sprite.texture = chevron
	sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	sprite.fixed_size = true
	sprite.pixel_size = MARK_PIXEL_SIZE
	sprite.no_depth_test = true
	sprite.layers = OVERLAY_LAYER
	_root.add_child(sprite)
	return sprite


func _material(color: Color, unshaded := true) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA if color.a < 1.0 else BaseMaterial3D.TRANSPARENCY_DISABLED
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED if unshaded else BaseMaterial3D.SHADING_MODE_PER_PIXEL
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	return m


# A deployable standing at `at`: Galaxies' props for it where it has them
# (KIT_PIECES), else a post with its name over it; and its reach.
func _deployable_node(kind: String, radius: float, friendly: bool, at: Vector3) -> Node3D:
	var root := Node3D.new()
	var color: Color = DEPLOY_COLORS.get(kind, Color.WHITE)
	if kind != "trap" or friendly:
		var reach := _reach(radius, color, friendly, at)
		if reach != null:
			root.add_child(reach)
	if KIT_PIECES.has(kind) and _kit(root, kind, at):
		_root.add_child(root)
		return root
	var post := MeshInstance3D.new()
	var cylinder := CylinderMesh.new()
	cylinder.top_radius = 0.12
	cylinder.bottom_radius = 0.22
	cylinder.height = 0.9 if kind != "spawn_beacon" else 1.6
	post.mesh = cylinder
	post.position.y = cylinder.height * 0.5
	post.material_override = _material(Color(color.r * 0.5, color.g * 0.5, color.b * 0.5), false)
	root.add_child(post)
	var light := MeshInstance3D.new()
	var bulb := SphereMesh.new()
	bulb.radius = 0.14
	bulb.height = 0.28
	light.mesh = bulb
	light.position.y = cylinder.height + 0.1
	light.material_override = _material(color)
	root.add_child(light)
	var label := Label3D.new()
	label.text = str(DEPLOY_NAMES.get(kind, kind)) + ("" if friendly else " (enemy)")
	label.modulate = color
	if font != null:
		label.font = font
	label.font_size = 32
	label.outline_size = 6
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.fixed_size = true
	label.pixel_size = 0.0008
	label.layers = OVERLAY_LAYER
	label.position.y = cylinder.height + 0.6
	root.add_child(label)
	_root.add_child(root)
	return root


# The ground's height under (x, z), looked for down from `from_y`; NAN if
# unknown (no client, or nothing there).
func _ground(x: float, z: float, from_y: float) -> float:
	var client: Object = _root.get("_client") if is_instance_valid(_root) else null
	if client == null:
		return NAN
	var y := float(client.get_ground_height(x, z, from_y))
	return y if y > -1e6 else NAN


# A kit's props (KIT_PIECES) under `root`, each set on the ground where it
# stands, and its lantern's light (KIT_LIGHTS). False if none were exported.
func _kit(root: Node3D, kind: String, at: Vector3) -> bool:
	var placed := 0
	var middle_y := _ground(at.x, at.z, at.y + 1.5)
	var lift := 0.0 if is_nan(middle_y) else middle_y - at.y
	for entry: Array in KIT_PIECES[kind]:
		var piece := DecorView.make_piece(str(entry[0]))
		if piece == null:
			continue
		var offset: Vector3 = entry[1]
		# On the crate: as high as the crate stands; on the ground: its own.
		var y := _ground(at.x + offset.x, at.z + offset.z, at.y + 1.5) if offset.y == 0.0 else NAN
		offset.y += (y - at.y) if not is_nan(y) else lift
		piece.transform = Transform3D(Basis(Vector3.UP, float(entry[2])), offset) * piece.transform
		root.add_child(piece)
		placed += 1
	if placed == 0:
		return false
	if KIT_LIGHTS.has(kind):
		var spec: Array = KIT_LIGHTS[kind]
		var lamp := OmniLight3D.new()
		lamp.position = (spec[0] as Vector3) + Vector3(0, lift, 0)
		lamp.light_color = spec[1]
		lamp.omni_range = float(spec[2])
		lamp.light_energy = 1.4
		lamp.shadow_enabled = false
		lamp.add_to_group(RoomLights.MOVING)
		lamp.distance_fade_enabled = true
		lamp.distance_fade_begin = 60.0
		lamp.distance_fade_length = 20.0
		root.add_child(lamp)
	return true


# A deployable's reach: soft motes of its color rising off the ground along
# its edge (`radius` from `at`), the ground followed round it; an enemy's
# fainter. Null if the edge is too small to draw.
func _reach(radius: float, color: Color, friendly: bool, at: Vector3) -> CPUParticles3D:
	if radius < 0.5:
		return null
	var points := PackedVector3Array()
	for i in REACH_POINTS:
		var a := TAU * float(i) / float(REACH_POINTS)
		var p := Vector3(cos(a) * radius, 0.0, sin(a) * radius)
		var y := _ground(at.x + p.x, at.z + p.z, at.y + 4.0)
		p.y = (y - at.y if not is_nan(y) else 0.0) + 0.05
		points.append(p)
	var motes := CPUParticles3D.new()
	motes.amount = clampi(roundi(TAU * radius * REACH_PER_METER * (1.0 if friendly else 0.6)), 16, 200)
	motes.lifetime = REACH_LIFETIME
	motes.preprocess = REACH_LIFETIME  # already risen when it's first seen
	motes.randomness = 1.0
	motes.local_coords = true
	motes.emission_shape = CPUParticles3D.EMISSION_SHAPE_POINTS
	motes.emission_points = points
	motes.direction = Vector3.UP
	motes.spread = 12.0
	motes.gravity = Vector3.ZERO
	motes.initial_velocity_min = REACH_RISE * 0.5
	motes.initial_velocity_max = REACH_RISE
	motes.scale_amount_min = 0.6
	motes.scale_amount_max = 1.0
	var fade := Gradient.new()
	var peak := 0.85 if friendly else 0.5
	fade.offsets = PackedFloat32Array([0.0, 0.2, 1.0])
	fade.colors = PackedColorArray([Color(color, 0.0), Color(color, peak), Color(color, 0.0)])
	motes.color_ramp = fade
	var quad := QuadMesh.new()
	quad.size = Vector2(0.16, 0.16)
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	m.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	m.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	m.vertex_color_use_as_albedo = true
	m.albedo_texture = _mote_texture()
	m.disable_fog = true
	quad.material = m
	motes.mesh = quad
	motes.visibility_range_end = 120.0
	return motes


func _mote_texture() -> Texture2D:
	if _mote == null:
		var g := Gradient.new()
		g.offsets = PackedFloat32Array([0.0, 0.35, 1.0])
		g.colors = PackedColorArray([Color(1, 1, 1, 1), Color(1, 1, 1, 0.55), Color(1, 1, 1, 0)])
		var t := GradientTexture2D.new()
		t.gradient = g
		t.fill = GradientTexture2D.FILL_RADIAL
		t.fill_from = Vector2(0.5, 0.5)
		t.fill_to = Vector2(1.0, 0.5)
		t.width = 32
		t.height = 32
		_mote = t
	return _mote


# `positions`: entity -> Vector3 (feet), everyone drawn this frame; `own`: our entity.
func update(field: Dictionary, positions: Dictionary, own: int, delta: float) -> void:
	_time += delta
	# Marks.
	var camera: Camera3D = _root.get_viewport().get_camera_3d() \
			if is_instance_valid(_root) and _root.is_inside_tree() else null
	var seen := {}
	for m: Dictionary in field.get("marks", []):
		var e := int(m["entity"])
		if not positions.has(e):
			continue
		seen[e] = true
		var node: Node3D = _marks.get(e)
		if node == null:
			node = _mark_node()
			_marks[e] = node
		var color: Color = MARK_COLORS[clampi(int(m.get("kind", 0)), 0, 2)]
		# On their head, over their hologram (their OverheadStack: bug report
		# 232), bobbing up off it; 2.6 m up while nothing's drawn to measure.
		var body := OverheadStack.body_of(e)
		if body != null and body.is_inside_tree():
			OverheadStack.hold(body, node, OverheadStack.SLOT_CHEVRON, 2.6)
			node.set_meta(OverheadStack.LIFT_META, MARK_BOB * (0.5 + 0.5 * sin(_time * 5.0)))
		else:
			OverheadStack.release(node)
			node.global_position = (positions[e] as Vector3) + Vector3(0, 2.6 + 0.12 * sin(_time * 5.0), 0)
		# The same size on screen through a scope as without, its point over
		# them, faded by the crosshair while scoped (bug report 184).
		if node is Sprite3D:
			# (Never shrunk at range as the hub's chevrons are: a mark is for
			# finding who it's on. The owner's call, bug report 232.)
			TeamTags.fit_marker(node as Sprite3D, camera, MARK_PIXEL_SIZE, color, node.global_position, true)
		else:
			node.set("modulate", color)
			node.set("pixel_size", LABEL_PIXEL_SIZE / TeamTags.zoom_of(camera))
	for e: int in _marks.keys():
		if not seen.has(e):
			(_marks[e] as Node).queue_free()
			_marks.erase(e)
	# Deployables.
	seen.clear()
	for d: Dictionary in field.get("deployables", []):
		var id := int(d["id"])
		seen[id] = true
		var node: Node3D = _deployables.get(id)
		if node == null:
			node = _deployable_node(str(d["kind"]), float(d.get("radius", 1.0)), bool(d.get("friendly", true)),
					d["position"])
			_deployables[id] = node
		node.global_position = d["position"]
	for id: int in _deployables.keys():
		if not seen.has(id):
			(_deployables[id] as Node).queue_free()
			_deployables.erase(id)
	# Clouds and strikes.
	seen.clear()
	var fx: Object = _root.get("_effects") if is_instance_valid(_root) else null
	for h: Dictionary in field.get("hazards", []):
		var key := "%s:%s:%s" % [str(h["kind"]), str(h["id"]), str(h["position"])]
		seen[key] = true
		if fx != null and _hazard_effects(fx, key, h):
			continue
		var mesh: MeshInstance3D = _hazards.get(key)
		if mesh == null:
			mesh = MeshInstance3D.new()
			var r := float(h.get("radius", 3.0))
			if str(h["kind"]) == "strike" or str(h["kind"]).begins_with("zone_"):
				var disc := CylinderMesh.new()
				disc.top_radius = r
				disc.bottom_radius = r
				disc.height = 0.08
				mesh.mesh = disc
			else:
				var ball := SphereMesh.new()
				ball.radius = r
				ball.height = r * 1.2
				mesh.mesh = ball
			mesh.material_override = _material(HAZARD_COLORS.get(str(h["kind"]), Color(0.8, 0.8, 0.8, 0.3)))
			_root.add_child(mesh)
			_hazards[key] = mesh
		var flat: bool = str(h["kind"]) == "strike" or str(h["kind"]).begins_with("zone_")
		mesh.global_position = (h["position"] as Vector3) + Vector3(0, 0.1 if flat else 0.6, 0)
		if str(h["kind"]) == "strike":
			mesh.visible = fmod(_time, 0.4) < 0.25
	for key: String in _hazards.keys():
		if not seen.has(key):
			var gone := _hazards[key] as Node
			for trail: Node in gone.get_meta("trails", []):
				if is_instance_valid(trail) and fx != null:
					fx.detach_trail(trail)  # (its smoke drifts off)
			gone.queue_free()
			_hazards.erase(key)
	# Performers' auras (everyone sees them).
	seen.clear()
	var performers: Dictionary = field.get("performers", {})
	for e: int in performers:
		if not positions.has(e):
			continue
		var p: Dictionary = performers[e]
		seen[e] = true
		var aura: Node3D = _auras.get(e)
		if aura == null:
			aura = _aura_node(str(p.get("style", "dance")), float(p.get("radius", 14.0)))
			_auras[e] = aura
		aura.global_position = (positions[e] as Vector3) + Vector3(0, 0.08, 0)
		var act: Dictionary = (field.get("actions", {}) as Dictionary).get(e, {})
		if str(act.get("action", "")) == FLOURISH and int(act.get("serial", 0)) != int(aura.get_meta("flourish", -1)):
			aura.set_meta("flourish", int(act.get("serial", 0)))
			aura.set_meta("flourished", _time)
		if str(p.get("style", "")) == "music":
			_play_song(e, song_file(str(p.get("choice", "")), str(p.get("instrument", ""))),
					(positions[e] as Vector3) + Vector3(0, 1.2, 0))
	for e: int in _auras.keys():
		if not seen.has(e):
			(_auras[e] as Node).queue_free()
			_auras.erase(e)
	_light_pools()
	for e: int in _songs.keys():
		if not seen.has(e) or str((performers.get(e, {}) as Dictionary).get("style", "")) != "music":
			(_songs[e] as Node).queue_free()
			_songs.erase(e)
	# Tags: flair, cloaked allies. (A companion wears an ally's green chevron
	# instead: HubUI's markers.)
	seen.clear()
	var want := {}
	var flair: Dictionary = field.get("flair", {})
	for e: int in flair:
		if int(flair[e]) & 1:
			want["flair:%d" % e] = ["*", Color(0.5, 0.95, 1.0), e, 2.05 + 0.15 * sin(_time * 3.0 + e)]
	for e: int in field.get("cloaked", PackedInt64Array()):
		if e != own:
			want["cloak:%d" % e] = ["(cloaked)", Color(0.6, 0.8, 1.0, 0.6), e, 2.0]
	for key: String in want:
		var w: Array = want[key]
		var e := int(w[2])
		if not positions.has(e):
			continue
		seen[key] = true
		var label: Label3D = _tags.get(key)
		if label == null:
			label = _label(str(w[0]), w[1], 30)
			_tags[key] = label
		# In their OverheadStack (bug report 232); its height only while
		# nothing's drawn there to measure.
		var body := OverheadStack.body_of(e)
		if body != null and body.is_inside_tree():
			OverheadStack.hold(body, label, OverheadStack.SLOT_FLAIR, float(w[3]))
		else:
			OverheadStack.release(label)
			label.global_position = (positions[e] as Vector3) + Vector3(0, float(w[3]), 0)
	for key: String in _tags.keys():
		if not seen.has(key):
			(_tags[key] as Node).queue_free()
			_tags.erase(key)


# How near the nearest Musician's song is to `at` (the camera): 1 within its
# full-volume reach, falling to 0 at SONG_REACH. The background music ducks
# under it (game/audio/music_player.gd's duck).
func song_nearness(at: Vector3) -> float:
	var near := 0.0
	for player: AudioStreamPlayer3D in _songs.values():
		if is_instance_valid(player) and player.is_inside_tree():
			var d := player.global_position.distance_to(at)
			near = maxf(near, clampf((SONG_REACH - d) / (SONG_REACH - SONG_UNIT * 2.0), 0.0, 1.0))
	return near


# The sample a Musician's song is played from: the song (a song id, else the
# first) and their instrument's part.
static func song_file(song: String, instrument: String) -> String:
	var part := str(Soldier.instrument_of(instrument)[3])
	return "%s_%s_main_lp.wav" % [song if song != "" else "song01", part if part != "" else "shorn"]


# Plays a performer's song from where they stand (started at the wall
# clock's place in it; a new song or instrument starts again there).
func _play_song(entity: int, file: String, at: Vector3) -> void:
	var player: AudioStreamPlayer3D = _songs.get(entity)
	if player != null and str(player.get_meta("file", "")) != file:
		player.queue_free()
		player = null
	if player == null:
		var stream := _song_stream(file)
		if stream == null:
			return
		player = AudioStreamPlayer3D.new()
		player.stream = stream
		player.set_meta("file", file)
		player.volume_db = SONG_DB
		player.unit_size = SONG_UNIT
		player.max_distance = SONG_REACH
		player.bus = &"SFX" if AudioServer.get_bus_index("SFX") >= 0 else &"Master"
		_root.add_child(player)
		_songs[entity] = player
		player.global_position = at
		player.play(fmod(Time.get_unix_time_from_system(), maxf(0.1, stream.get_length())))
	player.global_position = at


func _song_stream(file: String) -> AudioStreamWAV:
	if _song_streams.has(file):
		return _song_streams[file]
	var path := ProjectSettings.globalize_path(SONG_DIR + file)
	var wav: AudioStreamWAV = AudioStreamWAV.load_from_file(path) if FileAccess.file_exists(path) else null
	if wav != null:
		wav.loop_mode = AudioStreamWAV.LOOP_FORWARD
		wav.loop_begin = 0
		wav.loop_end = int(wav.get_length() * wav.mix_rate)
	_song_streams[file] = wav
	return wav


# A performer's stage effects (_auras'): the audience's lights spread to
# `radius` and the performer's own; nothing if they weren't exported.
func _aura_node(style: String, radius: float) -> Node3D:
	var root := Node3D.new()
	var lights := _entertainer_effect(AUDIENCE_LIGHTS)
	if lights != null:
		SwgParticles.widen(lights, radius)
		lights.position.y = LIGHTS_HEIGHT
		root.add_child(lights)
	var own := _entertainer_effect(str(PERFORMER_EFFECTS.get(style, PERFORMER_EFFECTS["dance"])))
	if own != null:
		# Not the colored lights' beams: Galaxies draws them along their way
		# out, swg_particles only facing the camera (soft squares round you).
		for emitter: Node in own.get_children():
			if str(emitter.name) == "beams":
				emitter.free()
		root.add_child(own)
	root.add_child(_pool(style))
	_root.add_child(root)
	return root


# The light round a performer (POOL_*), lit by _light_pools.
func _pool(style: String) -> SpotLight3D:
	var pool := SpotLight3D.new()
	pool.name = "Pool"
	pool.set_meta("colors", POOL_COLORS.get(style, POOL_COLORS["dance"]))
	pool.set_meta("glimmer", 0.18 if style == "music" else 0.0)
	pool.position.y = POOL_HEIGHT
	pool.rotation.x = -PI / 2
	pool.spot_range = POOL_RANGE
	pool.spot_angle = POOL_ANGLE
	pool.spot_angle_attenuation = 0.7  # (soft toward its edge)
	pool.add_to_group(RoomLights.MOVING)
	pool.light_energy = 0.0
	pool.light_specular = 0.3
	pool.shadow_enabled = false
	pool.distance_fade_enabled = true
	pool.distance_fade_begin = 50.0
	pool.distance_fade_length = 15.0
	return pool


# Each performer's light as it is now: its color, each on its own place in
# the round of them, its flourish, and its share of the light where they
# stand together.
func _light_pools() -> void:
	for e: int in _auras:
		var aura: Node3D = _auras[e]
		var pool := aura.get_node_or_null(^"Pool") as SpotLight3D
		if pool == null:
			continue
		var together := 0
		for other: Node3D in _auras.values():
			if other.global_position.distance_to(aura.global_position) <= POOL_TOGETHER:
				together += 1
		var colors: Array = pool.get_meta("colors")
		var at := _time / POOL_STEP + float(e % 97) * 0.618 * colors.size()
		pool.light_color = (colors[int(at) % colors.size()] as Color).lerp(
				colors[(int(at) + 1) % colors.size()], smoothstep(0.0, 1.0, fmod(at, 1.0)))
		var glimmer := float(pool.get_meta("glimmer")) * sin(at * 9.0) * sin(at * 5.3)
		var since := _time - float(aura.get_meta("flourished", -INF))
		var pulse := FLOURISH_ENERGY * pow(maxf(0.0, 1.0 - since / FLOURISH_TIME), 2.0)
		pool.light_energy = POOL_ENERGY * (1.0 + glimmer + pulse) / pow(maxf(together, 1), 0.8)


func _entertainer_effect(file: String) -> Node3D:
	var path := ENTERTAINER_EFFECTS + file
	return SwgParticles.load_effect(path) if FileAccess.file_exists(path) else null


# A hazard in Battlefront's effects (HAZARD_SMOKE, HAZARD_BURSTS); false if
# its kind has none (drawn as a shape).
func _hazard_effects(fx: Object, key: String, h: Dictionary) -> bool:
	var kind := str(h["kind"])
	if kind != "smoke" and not HAZARD_BURSTS.has(kind):
		return false
	var at: Vector3 = h["position"]
	var r := float(h.get("radius", 3.0))
	var node: Node3D = _hazards.get(key)
	if node == null:
		node = Node3D.new()
		_root.add_child(node)
		node.global_position = at
		_hazards[key] = node
		node.set_meta("next", 0.0)
		if kind == "smoke":
			# Plumes over its ground: one in the middle, a ring round it.
			var trails: Array = []
			var around := clampi(roundi(r * 1.2), 4, 10)
			for i in around + 1:
				var spot := Node3D.new()
				node.add_child(spot)
				if i > 0:
					var a := TAU * float(i) / float(around)
					spot.position = Vector3(cos(a), 0, sin(a)) * r * 0.6
				var trail: Node3D = fx.attach_trail(spot, HAZARD_SMOKE)
				if trail != null:
					trails.append(trail)
			node.set_meta("trails", trails)
			if trails.is_empty():
				node.queue_free()
				_hazards.erase(key)
				return false
	if HAZARD_BURSTS.has(kind) and _time >= float(node.get_meta("next", 0.0)):
		var burst: Array = HAZARD_BURSTS[kind]
		node.set_meta("next", _time + float(burst[1]))
		# Somewhere over its ground (a strike: where it'll land).
		var spot := at
		if kind != "strike":
			var a := randf() * TAU
			spot += Vector3(cos(a), 0, sin(a)) * r * sqrt(randf())
		if not fx.spawn_burst(str(burst[0]), spot + Vector3(0, 0.3, 0)):
			node.queue_free()
			_hazards.erase(key)
			return false
	return true


func clear() -> void:
	for group: Dictionary in [_marks, _deployables, _hazards, _tags, _auras, _songs]:
		for node: Variant in group.values():
			if node != null and is_instance_valid(node):
				(node as Node).queue_free()
		group.clear()
