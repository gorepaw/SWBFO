# Checks for the chat's kinds of lines (game/ui/chat_panel.gd) and its
# bubbles over speakers' heads (game/ui/chat_bubbles.gd):
# 1. Each kind's prefix and color; the input's label by the command typed.
# 2. Lines said aloud (/say, /yell) become bubbles over who said them (a
#    speaker's newest replacing their last); the rest don't; each goes once
#    its time's up.
# 3. Drawn: in front of the camera, not behind it or too far.
# Pass a path as the first user argument to save a screenshot.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const ChatPanel = preload("res://ui/chat_panel.gd")
const ChatBubbles = preload("res://ui/chat_bubbles.gd")

var _bubbles: ChatBubbles
var _panel: ChatPanel
var _camera: Camera3D
var _anchors := {}
var _shot := ""
var _frames := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")

	# 1. Kinds and labels.
	assert(ChatPanel.line_style({"from": "Han", "kind": "global"}) == ["Han:", ChatPanel.TEXT])
	assert(ChatPanel.line_style({"from": "", "kind": "global"}) == ["", ChatPanel.ACCENT])
	assert(ChatPanel.line_style({"from": "Han", "kind": "say"})[0] == "Han says:")
	assert(ChatPanel.line_style({"from": "Han", "kind": "yell"}) == ["Han yells:", ChatPanel.YELL_COLOR])
	assert(ChatPanel.line_style({"from": "Han", "kind": "emote"}) == ["", ChatPanel.EMOTE_COLOR])
	assert(ChatPanel.line_style({"from": "Leia", "kind": "whisper_in"})[0] == "Leia whispers:")
	assert(ChatPanel.line_style({"from": "Leia", "kind": "whisper_out"})[0] == "To Leia:")
	assert(ChatPanel.line_style({"from": "", "kind": "notice"}) == ["", ChatPanel.ACCENT])
	assert(ChatPanel.line_style({"from": "Han", "kind": "group"}) == ["[Group] Han:", ChatPanel.GROUP_COLOR])
	assert(ChatPanel.input_label("/g on me") == "Group:" and ChatPanel.input_shown("/g on me") == "on me")
	assert(ChatPanel.input_label("hello") == "All:")
	assert(ChatPanel.input_label("/s hi") == "Say:" and ChatPanel.input_label("/say hi") == "Say:")
	assert(ChatPanel.input_label("/Y hi") == "Yell:")
	assert(ChatPanel.input_label("/w Leia hi") == "To Leia:" and ChatPanel.input_label("/w") == "Whisper:")
	assert(ChatPanel.input_label("/r ok") == "Reply:" and ChatPanel.input_label("/me grins") == "Emote:")
	assert(ChatPanel.input_label("/bow") == "Command:")
	assert(ChatPanel.input_shown("/w Leia  meet me") == "meet me" and ChatPanel.input_shown("/w Leia") == "")
	assert(ChatPanel.input_shown("/say hi there") == "hi there" and ChatPanel.input_shown("hello") == "hello")
	assert(ChatPanel.input_shown("/bow Leia") == "/bow Leia")

	# 2. Bubbles from the lines said aloud.
	var world := Node3D.new()
	root.add_child(world)
	_camera = Camera3D.new()
	world.add_child(_camera)
	_camera.look_at_from_position(Vector3(0, 1.7, 6), Vector3(0, 1.7, 0))
	_camera.make_current()
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_bubbles = ChatBubbles.new(art)
	layer.add_child(_bubbles)
	_panel = ChatPanel.new(art)
	layer.add_child(_panel)
	var lines := [
		{"id": 1, "from": "Han", "text": "Everyone into the hangar", "kind": "global", "entity": 0},
		{"id": 2, "from": "Han", "text": "first", "kind": "say", "entity": 7},
		{"id": 3, "from": "Han", "text": "Chewie, we're home. Punch it when the deflector shield is down, and not a moment before.",
				"kind": "say", "entity": 7},
		{"id": 4, "from": "Leia", "text": "LOOK OUT!", "kind": "yell", "entity": 8},
		{"id": 5, "from": "Leia", "text": "Leia bows to you.", "kind": "emote", "entity": 8},
		{"id": 6, "from": "Lando", "text": "meet me at the cantina", "kind": "whisper_in", "entity": 0},
		{"id": 7, "from": "Lando", "text": "on my way", "kind": "whisper_out", "entity": 0},
		{"id": 8, "from": "", "text": "Lando is not online.", "kind": "notice", "entity": 0},
		{"id": 9, "from": "Bossk", "text": "far away", "kind": "say", "entity": 9},
		{"id": 10, "from": "Greedo", "text": "behind you", "kind": "say", "entity": 10},
	]
	_bubbles.add(lines)
	_panel.add(lines)
	var speakers := _bubbles.speakers()
	speakers.sort()
	assert(speakers == [7, 8, 9, 10], "speakers: %s" % [speakers])
	assert(str(_bubbles._bubbles[7]["text"]).begins_with("Chewie"), "the newest replaces the last")
	assert(bool(_bubbles._bubbles[8]["yell"]) and not bool(_bubbles._bubbles[7]["yell"]))
	_anchors = {7: Vector3(-1.2, 2.2, 0), 8: Vector3(1.4, 2.2, -1), 9: Vector3(0, 2.2, -200), 10: Vector3(0, 2.2, 12)}
	_bubbles.tick(0.0, _camera, _anchors)
	# Time's up: the short ones go first.
	var probe := ChatBubbles.new(art)
	probe.add([{"text": "hi", "kind": "say", "entity": 1}, {"text": "x".repeat(300), "kind": "yell", "entity": 2}])
	probe.tick(ChatBubbles.LINGER + 1.0, _camera, {})
	assert(probe.has_bubble(2) and not probe.has_bubble(1))
	probe.tick(ChatBubbles.MOST, _camera, {})
	assert(probe.speakers().is_empty())
	probe.free()


func _process(_delta: float) -> bool:
	if _bubbles == null:
		quit(1)
		return true
	_frames += 1
	_bubbles.tick(0.0, _camera, _anchors)
	if _frames == 1:
		_panel.open()
		_panel._edit.text = "/w Lando on my way"
	if _frames < 4:
		return false
	# 3. In front: drawn; far off or behind the camera: not.
	var from := _camera.global_position
	assert(not _camera.is_position_behind(_anchors[7]) and from.distance_to(_anchors[7]) < ChatBubbles.REACH)
	assert(from.distance_to(_anchors[9]) > ChatBubbles.REACH and _camera.is_position_behind(_anchors[10]))
	if _shot != "":
		var image := root.get_viewport().get_texture().get_image()
		image.save_png(_shot)
		print("saved ", _shot)
	print("chat_bubbles_test: all passed")
	quit(0)
	return true
