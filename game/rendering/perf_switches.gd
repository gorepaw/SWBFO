# The frame-time savers (admin report 258: 20-30 fps in the towns), each
# one switch, so tools/perf_probe.gd can measure the game with and without
# it. All on; none changes what's seen up close or how the game plays.
#
#   SWBFO_PERF_OFF=people_anim,far_gate   # those off from the start
#
# Each takes effect at once. The client's own-state cache is the client's:
# SwbfoClient.set_getter_cache.
extends RefCounted

# Townspeople and creatures (an AnimationPlayer each) animated less often
# off screen and far off (game_session's _animate_people; soldiers aren't).
static var people_anim := _on(&"people_anim")
# No sun shadow from people far off (a few pixels in the last cascade).
static var people_shadow := _on(&"people_shadow")
# The quest log's, inventory's, shops' and workbench's data gathered every
# frame only while one of the screens is open; four times a second otherwise
# (hub_ui's _sync_screen_data).
static var screen_sync := _on(&"screen_sync")
# A town's smoke, steam and fires (CPUParticles3D, simulated on the CPU
# whether drawn or not) and its placed creatures' idle clips stopped past
# where they're drawn (SwgCity.gate_far).
static var far_gate := _on(&"far_gate")
# A building's rooms casting the sun's shadow only near it (from outside,
# its shell's shadow is theirs): SwgCity.gate_far.
static var room_shadow := _on(&"room_shadow")
# Round 2 (2026-12-24):
# The catalog's items by id built once a catalog, not on every call (hub_ui's
# _catalog_lookup: it was built again each time, twice a screen sync).
static var item_lookup := _on(&"item_lookup")
# The reticle's line stopped on people as drawn this frame, not on a list
# of them built again before the client steps (game_session's _aim_people).
static var aim_list := _on(&"aim_list")
# The client's people handed out as last built while nothing about them
# changed (SwbfoClient.set_remote_cache, set from here each frame).
static var remote_cache := _on(&"remote_cache")
# A townsperson or creature standing as it stood last frame (the same
# state from the client) not posed again (game_session's _update_person).
static var people_skip := _on(&"people_skip")
# Holograms (TeamTags: places', people's, a match's soldiers') in view past
# 120 m worked out every 4th frame, staggered, not every frame.
static var far_icons := _on(&"far_icons")
# A city battle's bolts, hits and blasts each told their gun from one copy
# of the client's people a call, not a copy each (SwbfoClient.set_shot_owners,
# set from game_session each frame).
static var shot_owners := _on(&"shot_owners")
# The reticle naming a world vehicle by its class's label from a list of the
# labels (SwbfoClient.get_vehicle_labels), not from every class built in full
# each frame (battle_ui's _world_vehicle_candidates).
static var vehicle_labels := _on(&"vehicle_labels")
# Vehicles past 150 m having their effects (damage smoke, wakes, engine
# glow) and engine sound worked out every 4th frame, staggered, not every
# frame (vehicles.gd's update).
static var far_vehicles := _on(&"far_vehicles")

# Round 3 (2027-01-01):
# Battlefront's HUD keeping what each element of its layout draws until what
# it's drawn from changes, and not drawn again while nothing has (bf2_hud's
# _mark).
static var hud_hold := _on(&"hud_hold")
# Whether the map hides each overhead icon looked at again 5 times a second,
# twice a second past 120 m, not as often as 8 a frame gets round to it
# (team_tags).
static var icon_looks := _on(&"icon_looks")


static func _on(switch: StringName) -> bool:
	return not OS.get_environment("SWBFO_PERF_OFF").split(",", false).has(str(switch))


# Every switch by name (perf_probe's A/B).
static func names() -> Array[StringName]:
	return [&"people_anim", &"people_shadow", &"screen_sync", &"far_gate",
			&"room_shadow", &"item_lookup", &"aim_list", &"remote_cache", &"people_skip", &"far_icons",
			&"shot_owners", &"vehicle_labels", &"far_vehicles",
			&"hud_hold", &"icon_looks"]


static func is_on(switch: StringName) -> bool:
	match switch:
		&"people_anim": return people_anim
		&"people_shadow": return people_shadow
		&"screen_sync": return screen_sync
		&"far_gate": return far_gate
		&"room_shadow": return room_shadow
		&"item_lookup": return item_lookup
		&"aim_list": return aim_list
		&"remote_cache": return remote_cache
		&"people_skip": return people_skip
		&"far_icons": return far_icons
		&"shot_owners": return shot_owners
		&"vehicle_labels": return vehicle_labels
		&"far_vehicles": return far_vehicles
		&"hud_hold": return hud_hold
		&"icon_looks": return icon_looks
	return false


static func set_on(switch: StringName, on: bool) -> void:
	match switch:
		&"people_anim": people_anim = on
		&"people_shadow": people_shadow = on
		&"screen_sync": screen_sync = on
		&"far_gate": far_gate = on
		&"room_shadow": room_shadow = on
		&"item_lookup": item_lookup = on
		&"aim_list": aim_list = on
		&"remote_cache": remote_cache = on
		&"people_skip": people_skip = on
		&"far_icons": far_icons = on
		&"shot_owners": shot_owners = on
		&"vehicle_labels": vehicle_labels = on
		&"far_vehicles": far_vehicles = on
		&"hud_hold": hud_hold = on
		&"icon_looks": icon_looks = on
