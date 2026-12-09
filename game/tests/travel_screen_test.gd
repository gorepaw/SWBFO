# Checks for the travel terminal's list (game/ui/travel_screen.gd): a starport
# with several travel terminals of one name (Mos Eisley's concourse has three)
# is one destination, the first of them (where the server lands you), and the
# terminal you stand at is left out, as each of its namesakes is.
#
#   <godot> --headless --path game --script res://tests/travel_screen_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const TravelScreen = preload("res://ui/travel_screen.gd")


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var screen := TravelScreen.new(art)
	root.add_child(screen)
	var points := [
		{"name": "Anchorhead Shuttleport", "kind": "travel", "detail": "Anchorhead", "position": Vector3(0, 0, 0)},
		{"name": "Mos Eisley Starport", "kind": "starport", "detail": "Mos Eisley", "position": Vector3(3500, 0, 0)},
		{"name": "Mos Eisley Starport", "kind": "starport", "detail": "Mos Eisley", "position": Vector3(3600, 0, 0)},
		{"name": "Mos Eisley Starport", "kind": "starport", "detail": "Mos Eisley", "position": Vector3(3610, 0, 0)},
		{"name": "Mos Eisley Shuttleport", "kind": "travel", "detail": "Mos Eisley", "position": Vector3(3400, 0, 0)},
	]
	screen.open_travel("Anchorhead Shuttleport", points, 1000)
	var names: Array = screen._destinations.map(func(d: Dictionary) -> String: return str(d["name"]))
	assert(names == ["Mos Eisley Shuttleport", "Mos Eisley Starport"], "listed: %s" % [names])
	assert(is_equal_approx(float(screen._destinations[1]["distance"]), 3500.0), "the first terminal of the name")

	# At the starport itself: neither its own name nor its namesakes.
	screen.open_travel("Mos Eisley Starport", points, 1000)
	names = screen._destinations.map(func(d: Dictionary) -> String: return str(d["name"]))
	assert(names == ["Mos Eisley Shuttleport", "Anchorhead Shuttleport"], "from the starport: %s" % [names])
	print("travel_screen_test: OK")
	quit(0)
