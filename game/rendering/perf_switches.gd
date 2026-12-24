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


static func _on(switch: StringName) -> bool:
	return not OS.get_environment("SWBFO_PERF_OFF").split(",", false).has(str(switch))


# Every switch by name (perf_probe's A/B).
static func names() -> Array[StringName]:
	return [&"people_anim", &"people_shadow", &"screen_sync", &"far_gate",
			&"room_shadow"]


static func is_on(switch: StringName) -> bool:
	match switch:
		&"people_anim": return people_anim
		&"people_shadow": return people_shadow
		&"screen_sync": return screen_sync
		&"far_gate": return far_gate
		&"room_shadow": return room_shadow
	return false


static func set_on(switch: StringName, on: bool) -> void:
	match switch:
		&"people_anim": people_anim = on
		&"people_shadow": people_shadow = on
		&"screen_sync": screen_sync = on
		&"far_gate": far_gate = on
		&"room_shadow": room_shadow = on
