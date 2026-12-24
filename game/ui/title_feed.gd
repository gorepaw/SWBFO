# The title screen's news and the galaxy's status, from swbfo.com: the
# newest posts (the launcher's copy of news.json first, <install>/state/
# news.json, so they show at once; then the site's own) and how many are
# playing (GET /api/public/status, again every STATUS_EVERY while the title
# shows: the Worker caches it a minute). Never waits on the network: what's
# known shows, and `changed` says when there's more. Nothing is fetched in a
# headless run (tests, servers).
extends Node

signal changed

const SITE := "https://swbfo.com"
const STATUS_EVERY := 120.0  # s
const RETRY_AFTER := 15.0    # s: asked again after a failure
const TIMEOUT := 20.0        # s (the title's first frames can take seconds, compiling the city's shaders)
const FIRST_ASK_AFTER := 1.0  # s of frames: not asked from inside the menu's own loading
const MAX_POSTS := 5

# [{date, title, tag ("patch"/"news"), url}], newest first.
var posts: Array = []
# {} not heard yet; {online: bool, players: int}; {error: true} unreachable.
var galaxy: Dictionary = {}
var active := true           # asking for the status again (main_menu: while the title shows)
var _news_http: HTTPRequest
var _status_http: HTTPRequest
var _since_status := 0.0
var _since_news := 0.0
var _news_tries := 0
var _started := false


func _ready() -> void:
	posts = parse_news(_launcher_copy())
	if DisplayServer.get_name().to_lower().contains("headless"):
		set_process(false)
		return
	_news_http = HTTPRequest.new()
	_news_http.timeout = TIMEOUT
	add_child(_news_http)
	_news_http.request_completed.connect(_on_news)
	_status_http = HTTPRequest.new()
	_status_http.timeout = TIMEOUT
	add_child(_status_http)
	_status_http.request_completed.connect(_on_status)


func _process(delta: float) -> void:
	_since_news += delta
	_since_status += delta
	if not _started:
		if _since_status < FIRST_ASK_AFTER:
			return
		_started = true
		_request_news()
		_request_status()
		return
	if _news_tries > 0 and _news_tries < 3 and _since_news >= RETRY_AFTER:
		_request_news()
	if active and _since_status >= STATUS_EVERY:
		_request_status()


# (Asked at most three times; _news_tries is 0 once it's in.)
func _request_news() -> void:
	_since_news = 0.0
	_news_tries += 1
	if _news_http.get_http_client_status() == HTTPClient.STATUS_DISCONNECTED:
		_news_http.request(SITE + "/news.json")


func _request_status() -> void:
	_since_status = 0.0
	if _status_http.get_http_client_status() != HTTPClient.STATUS_DISCONNECTED:
		return  # (the last ask still out)
	if _status_http.request(SITE + "/api/public/status") != OK:
		galaxy = {"error": true}
		changed.emit()


func _on_news(result: int, code: int, _headers: PackedStringArray, body: PackedByteArray) -> void:
	if result != HTTPRequest.RESULT_SUCCESS or code != 200:
		print("title feed: news.json not read (result %d, HTTP %d)" % [result, code])
		return  # (asked again: _process)
	var fresh := parse_news(body.get_string_from_utf8())
	_news_tries = 0
	if not fresh.is_empty():
		posts = fresh
		changed.emit()


func _on_status(result: int, code: int, _headers: PackedStringArray, body: PackedByteArray) -> void:
	galaxy = parse_status(body.get_string_from_utf8()) if result == HTTPRequest.RESULT_SUCCESS and code == 200 \
			else {"error": true}
	if galaxy.has("error"):
		print("title feed: status not read (result %d, HTTP %d)" % [result, code])
		_since_status = STATUS_EVERY - RETRY_AFTER  # (asked again soon)
	changed.emit()


# /api/public/status's answer as {online, players}; {error: true} if it isn't one.
static func parse_status(json: String) -> Dictionary:
	var data: Variant = JSON.parse_string(json)
	if not (data is Dictionary):
		return {"error": true}
	var status: Variant = (data as Dictionary).get("status")
	var players := int((status as Dictionary).get("players", 0)) if status is Dictionary else 0
	return {"online": bool((data as Dictionary).get("online", false)), "players": players}


# news.json's posts, newest first (same-day posts in the file's order), at
# most MAX_POSTS, each with its page on the site (launcher/news.cpp's
# news_anchor, web/site/news.js's anchor: keep them in step).
static func parse_news(json: String) -> Array:
	var data: Variant = JSON.parse_string(json) if json != "" else null
	if not (data is Array):
		return []
	var out: Array = []
	for i in (data as Array).size():
		var p: Variant = data[i]
		if not (p is Dictionary) or str((p as Dictionary).get("title", "")) == "":
			continue
		var date := str(p.get("date", ""))
		var title := str(p.get("title", ""))
		var version := str(p.get("version", ""))
		out.append({"date": date, "title": title, "tag": "patch" if str(p.get("tag", "")) == "patch" else "news",
				"url": SITE + "/news.html#" + anchor(date, title, version), "order": i})
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return str(a["date"]) > str(b["date"]) or (str(a["date"]) == str(b["date"]) and int(a["order"]) < int(b["order"])))
	return out.slice(0, MAX_POSTS)


# A post's anchor on news.html: "v<version>" for patch notes, else
# "<date>-<title slug>".
static func anchor(date: String, title: String, version: String) -> String:
	if version != "":
		return "v" + version
	var out := date + "-"
	var dash := true
	for ch in title.to_lower():
		if (ch >= "a" and ch <= "z") or (ch >= "0" and ch <= "9"):
			out += ch
			dash = false
		elif not dash:
			out += "-"
			dash = true
	return out.rstrip("-")


# "December 23" for "2026-12-23" (the date itself if it isn't one).
static func date_text(date: String) -> String:
	const MONTHS := ["January", "February", "March", "April", "May", "June", "July", "August", "September",
			"October", "November", "December"]
	var parts := date.split("-")
	if parts.size() != 3 or not parts[1].is_valid_int() or not parts[2].is_valid_int():
		return date
	var month := int(parts[1])
	return "%s %d" % [MONTHS[month - 1], int(parts[2])] if month >= 1 and month <= 12 else date


# The installed build ("Build 2026.12.23.3"), from the launcher's
# state/installed.json beside the game; "Development build" without one.
static func build_text() -> String:
	var installed := OS.get_executable_path().get_base_dir().get_base_dir().path_join("state/installed.json")
	if FileAccess.file_exists(installed):
		var manifest: Variant = JSON.parse_string(FileAccess.get_file_as_string(installed))
		if manifest is Dictionary and str((manifest as Dictionary).get("version", "")) != "":
			var channel := str((manifest as Dictionary).get("channel", ""))
			return "Build %s%s" % [manifest["version"], "" if channel in ["", "stable"] else " (%s)" % channel]
	return "Development build"


static func _launcher_copy() -> String:
	var path := OS.get_executable_path().get_base_dir().get_base_dir().path_join("state/news.json")
	return FileAccess.get_file_as_string(path) if FileAccess.file_exists(path) else ""
