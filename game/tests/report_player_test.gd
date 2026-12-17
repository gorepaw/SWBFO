# Checks for the pause menu's Report Player page (game/ui/pause_menu.gd), against a stand-in client:
# 1. The main page offers it; its page opens and draws (names to pick, reasons, details).
# 2. The names offered: the aimed player first (and filling the name box), then those from chat, then
#    those near, each once, at most six.
# 3. Send needs a name and a reason; it asks for the report with the reason's number and the details.
# 4. The server's notice ends the wait: "Report sent" clears the form, "Report not sent" keeps it;
#    no answer in time keeps it too.
# 5. The chat panel lists who lately spoke, newest first, without us, whispers we sent or the system.
# Pass a path as the first user argument to save a screenshot of the page.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const PauseMenu = preload("res://ui/pause_menu.gd")
const ChatPanel = preload("res://ui/chat_panel.gd")
const Settings = preload("res://ui/settings.gd")


class FakeClient:
	extends RefCounted
	var notice := ""
	var notice_id := 1
	func get_player_status() -> Dictionary: return {"notice": notice, "notice_id": notice_id}
	func answer(text: String) -> void:
		notice = text
		notice_id += 1


var _menu: PauseMenu
var _client := FakeClient.new()
var _asked: Array = []
var _shot := ""
var _frames := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var settings := Settings.new()
	for action: Array in Settings.ACTIONS:
		settings.bindings[action[0]] = action[2]
	settings.apply()
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_menu = PauseMenu.new(art)
	_menu.settings = settings
	layer.add_child(_menu)
	_menu.player_report_requested.connect(func(target: String, reason: int, text: String) -> void:
		_asked.append([target, reason, text]))
	_menu.open()

	# 1. The page opens from the main one.
	assert(_menu.REPORT_REASONS.size() == 6 and _menu.REPORT_REASONS[1] == "Offensive name")
	_menu._on_click("report", Vector2.ZERO)
	assert(_menu._page == "report" and _menu._rep_name.visible and _menu._rep_text.visible and not _menu._bug_edit.visible)

	# 2. The names: aimed first (and in the box), chat next, then near; each once, six at most.
	_menu.set_report_candidates("Bossk", ["Han", "Bossk", "Leia", "Chewie", "Lando", "Wedge"], ["Greedo", "Han", "Bossk"])
	assert(_menu._rep_picks == ["Bossk", "Greedo", "Han", "Leia", "Chewie", "Lando"], "picks: %s" % [_menu._rep_picks])
	assert(_menu._rep_name.text == "Bossk")
	_menu.set_report_candidates("", [], ["Dengar"])
	assert(_menu._rep_picks == ["Dengar"] and _menu._rep_name.text == "Bossk")  # (nobody aimed at: what's typed stays)
	_menu._on_click("rep_pick:0", Vector2.ZERO)
	assert(_menu._rep_name.text == "Dengar")

	# 3. Send needs a name and a reason.
	_menu._rep_name.text = ""
	_menu._on_click("rep_reason:2", Vector2.ZERO)
	assert(not _menu.report_ready())
	_menu._on_click("rep_send", Vector2.ZERO)
	assert(_asked.is_empty())
	_menu._rep_name.text = "  Bossk "
	_menu._rep_text.text = " Flying over the cantina. "
	assert(_menu.report_ready())
	_menu._on_click("rep_send", Vector2.ZERO)
	assert(_asked == [["Bossk", 2, "Flying over the cantina."]], "asked: %s" % [_asked])
	# The details stop at 1000 characters.
	_menu._rep_text.text = "x".repeat(1200)
	_menu._rep_text.text_changed.emit()
	assert(_menu._rep_text.text.length() == 1000)

	# 4. The wait: a refusal keeps the form; no answer keeps it; an answer of "sent" clears it.
	_menu.player_report_sent(_client)
	_menu._process(0.1)
	assert(_menu._rep_client != null)
	_menu._on_click("rep_send", Vector2.ZERO)
	assert(_asked.size() == 1)  # (waiting: not sent twice)
	_client.answer("Report not sent: one a minute, please; wait a moment and send it again.")
	_menu._process(0.1)
	assert(_menu._rep_client == null and _menu._rep_feedback.begins_with("Report not sent") and _menu._rep_name.text == "  Bossk ")
	_menu.player_report_sent(_client)
	_menu._process(_menu.BUG_WAIT + 1.0)
	assert(_menu._rep_client == null and _menu._rep_feedback.begins_with("No answer") and _menu._rep_reason == 2)
	_menu.player_report_sent(_client)
	_client.answer("Some other notice")  # (not ours: waits on)
	_menu._process(0.1)
	assert(_menu._rep_client != null)
	_client.answer("Report sent. Thank you.")
	_menu._process(0.1)
	assert(_menu._rep_client == null and _menu._rep_feedback == "Report sent. Thank you." and _menu._rep_reason == -1
			and _menu._rep_name.text == "" and _menu._rep_text.text == "")

	# 5. Who lately spoke.
	var chat := ChatPanel.new(art)
	chat.add([{"from": "Han", "text": "hi", "kind": "global"}, {"from": "", "text": "Leia came online.", "kind": "global"},
			{"from": "Leia", "text": "hello", "kind": "say"}, {"from": "Me", "text": "yo", "kind": "global"},
			{"from": "Han", "text": "again", "kind": "yell"}, {"from": "Bossk", "text": "(sent)", "kind": "whisper_out"},
			{"from": "Greedo", "text": "psst", "kind": "whisper_in"}, {"from": "Cad", "text": "[x]", "kind": "notice"}])
	assert(chat.recent_speakers("Me") == ["Greedo", "Han", "Leia"], "speakers: %s" % [chat.recent_speakers("Me")])
	assert(chat.recent_speakers("Me", 2) == ["Greedo", "Han"])
	chat.free()

	# Drawn with picks, a reason chosen and the answer showing.
	_menu.set_report_candidates("Bossk", ["Han", "Leia", "Chewie"], ["Greedo"])
	_menu._rep_reason = 3
	_menu._rep_text.text = "He's flying through walls."
	_menu._rep_feedback = "Report not sent: there's no player named Bosk."


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 4:
		return false
	if _shot != "":
		var image := root.get_viewport().get_texture().get_image()
		image.save_png(_shot)
		print("saved ", _shot)
	print("report_player_test: all passed")
	quit(0)
	return true
