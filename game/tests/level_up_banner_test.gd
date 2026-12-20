# A profession level up shows one banner (bug report 39): the client's own
# count ("Entertainer reached level 25") and the server's notice for it,
# which adds a perk tier's line, are the same level up, and the fuller one is
# kept, whichever came first. A different level isn't taken for it ("level 2"
# and "level 25").
#
#   godot --headless --path game --script res://tests/level_up_banner_test.gd
extends SceneTree

const HubUI = preload("res://scenes/hub_ui.gd")

const SHORT := "Entertainer reached level 25"
const FULL := "Entertainer reached level 25: a trainer can teach you a level-25 perk"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _banners(hub: Node) -> Array:
	var out: Array = []
	if not hub._level_up_active.is_empty():
		out.append(str(hub._level_up_active.get("detail", "")))
	for q: Dictionary in hub._level_up_queue:
		out.append(str(q.get("detail", "")))
	return out


func _fresh() -> Node:
	var hub: Node = HubUI.new()
	hub._level_up_active = {}
	hub._level_up_queue = []
	hub._level_up_time = 0.0
	return hub


func _initialize() -> void:
	var hub := _fresh()
	hub._queue_level_up("PROFESSION LEVEL UP", SHORT)
	hub._queue_level_up("PROFESSION LEVEL UP", FULL)
	_check(_banners(hub) == [FULL], "own count first, then the notice: one banner, the fuller (%s)" % [_banners(hub)])
	hub.free()

	hub = _fresh()
	hub._queue_level_up("PROFESSION LEVEL UP", FULL)
	hub._queue_level_up("PROFESSION LEVEL UP", SHORT)
	_check(_banners(hub) == [FULL], "notice first: the short one dropped (%s)" % [_banners(hub)])
	hub.free()

	# Queued behind another banner, too.
	hub = _fresh()
	hub._queue_level_up("PROFESSION LEVEL UP", "Rifleman reached level 7")
	hub._queue_level_up("PROFESSION LEVEL UP", SHORT)
	hub._queue_level_up("PROFESSION LEVEL UP", FULL)
	_check(_banners(hub) == ["Rifleman reached level 7", FULL], "queued: merged (%s)" % [_banners(hub)])
	hub.free()

	hub = _fresh()
	hub._queue_level_up("PROFESSION LEVEL UP", "Entertainer reached level 2")
	hub._queue_level_up("PROFESSION LEVEL UP", SHORT)
	_check(_banners(hub).size() == 2, "level 2 and level 25 are two banners (%s)" % [_banners(hub)])
	hub.free()

	# Bug report 118: the server's notice shares its line with another's from
	# the same tick: still the one banner, the rest left for the feed.
	hub = _fresh()
	hub._queue_level_up("PROFESSION LEVEL UP", SHORT)
	var rest: String = hub._take_level_ups("Healed Kaa for 120  |  " + FULL + "  |  +40 Cr")
	_check(_banners(hub) == [FULL], "a shared line: one banner (%s)" % [_banners(hub)])
	_check(rest == "Healed Kaa for 120  |  +40 Cr", "the rest kept for the feed (%s)" % rest)
	_check(hub._take_level_ups("Doctor reached level 22") == "", "a level up alone: nothing left")
	hub.free()


func _process(_delta: float) -> bool:
	print("level_up_banner_test: ", "all passed" if _failures == 0 else "%d failed" % _failures)
	quit(1 if _failures > 0 else 0)
	return true
