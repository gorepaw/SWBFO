# The chat end to end through the bindings (SwbfoServer, SwbfoClient): a
# hosted Mos Eisley hub (its emotes read from the export, if run) and two
# players typing as the chat window sends (send_chat, with whom they aim
# at): a /say both hear (a line with who said it: a bubble), a whisper and
# its reply, and an emote at the other.
#
#   <godot> --path game --script res://tests/chat_live_test.gd
extends SceneTree

var _server: Object
var _a: Object
var _b: Object
var _seen_a: Array = []
var _seen_b: Array = []
var _time := 0.0
var _step := 0
var _step_at := 0.0
var _db := ""


func _initialize() -> void:
	_db = ProjectSettings.globalize_path("res://chat_live_temp.sqlite")
	_remove_db()
	_server = ClassDB.instantiate("SwbfoServer")
	_server.set_database(_db)
	assert(_server.set_hub(ProjectSettings.globalize_path("res://hubs/mos_eisley.ini")) == OK)
	var bake := ProjectSettings.globalize_path("res://imported_assets/terrain/tatooine")
	assert(_server.start(0, bake, Vector2(3500, -4800)) == OK)
	var at := "127.0.0.1:%d" % _server.get_port()
	_a = ClassDB.instantiate("SwbfoClient")
	_b = ClassDB.instantiate("SwbfoClient")
	assert(_a.start(at, bake, "Ahsoka") == OK and _b.start(at, bake, "Bossk") == OK)


func _process(delta: float) -> bool:
	_time += delta
	_server.update()
	for c: Object in [_a, _b]:
		c.update()
	_seen_a.append_array(_a.take_chat())
	_seen_b.append_array(_b.take_chat())
	var since := _time - _step_at
	match _step:
		0:
			if _a.get_status() == "connected" and _b.get_status() == "connected" and since > 1.0:
				_a.send_chat("/say Hello there")
				_next()
			elif _time > 30.0:
				return _fail("not connected: %s %s" % [_a.get_status(), _b.get_status()])
		1:
			if since > 1.0:
				var said := _find(_seen_b, "say", "Hello there")
				if said.is_empty() or str(said["from"]) != "Ahsoka" or int(said["entity"]) != int(_a.get_entity_id()):
					return _fail("Bossk didn't hear Ahsoka say it, over her: %s" % [_seen_b])
				_b.send_chat("/w ahsoka psst")
				_next()
		2:
			if since > 1.0:
				if _find(_seen_a, "whisper_in", "psst").is_empty() or _find(_seen_b, "whisper_out", "psst").is_empty():
					return _fail("whisper: %s / %s" % [_seen_a, _seen_b])
				_a.send_chat("/r what?")
				_next()
		3:
			if since > 1.0:
				if _find(_seen_b, "whisper_in", "what?").is_empty():
					return _fail("reply: %s" % [_seen_b])
				_a.send_chat("/bow", _b.get_entity_id())
				_next()
		4:
			if since > 1.0:
				var exported := FileAccess.file_exists("res://imported_assets/chat/socials.tsv")
				if exported and (_find(_seen_a, "emote", "You bow to Bossk.").is_empty() \
						or _find(_seen_b, "emote", "Ahsoka bows to you.").is_empty()):
					return _fail("emote: %s / %s" % [_seen_a, _seen_b])
				print("seen by Bossk: ", _seen_b.map(func(l: Dictionary) -> String:
					return "%s [%s] %s" % [l["kind"], l["from"], l["text"]]))
				print("chat_live_test: all passed")
				_finish(0)
				return true
	return false


func _next() -> void:
	_step += 1
	_step_at = _time


func _find(seen: Array, kind: String, text: String) -> Dictionary:
	for line: Dictionary in seen:
		if str(line["kind"]) == kind and str(line["text"]) == text:
			return line
	return {}


func _fail(why: String) -> bool:
	push_error("chat_live_test: " + why)
	_finish(1)
	return true


func _finish(code: int) -> void:
	for c: Object in [_a, _b]:
		c.leave()
	_server.stop()
	_remove_db()
	quit(code)


func _remove_db() -> void:
	for suffix in ["", "-shm", "-wal"]:
		if FileAccess.file_exists(_db + suffix):
			DirAccess.remove_absolute(_db + suffix)
