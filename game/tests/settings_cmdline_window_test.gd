# Checks that the command line's window flags beat the saved display settings
# (game/ui/settings.gd, Settings._cmdline_controls_window / apply_display):
# agents and tests open windows on the second monitor with --screen 1 or
# --position 1920,306, and the saved monitor, mode and size must not move them.
# Players pass none of these, so their settings still apply.
extends SceneTree

const Settings = preload("res://ui/settings.gd")

var _failures: PackedStringArray = []


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)
		push_error("settings_cmdline_window_test: " + what)


func _initialize() -> void:
	var controls := Settings._cmdline_controls_window
	_check(controls.call(PackedStringArray(["--screen", "1"])), "--screen 1 controls the window")
	_check(controls.call(PackedStringArray(["--position", "1920,306"])), "--position controls the window")
	_check(controls.call(PackedStringArray(["--resolution", "1360x768"])), "--resolution controls the window")
	for flag in ["--windowed", "--fullscreen", "-f", "-w"]:
		_check(controls.call(PackedStringArray(["--path", "game", flag])), flag + " controls the window")
	_check(controls.call(PackedStringArray(["--screen=1"])), "--screen=1 controls the window")
	_check(not controls.call(PackedStringArray()), "no arguments: the settings rule")
	_check(not controls.call(PackedStringArray(["--headless", "--path", "game", "--script", "res://x.gd"])),
			"unrelated engine flags: the settings rule")
	_check(not controls.call(PackedStringArray(["--rendering-driver", "vulkan", "--fixed-fps", "60"])),
			"flags that only look similar: the settings rule")

	# Headless apply_display returns before touching a window, with or without
	# the flags, and doesn't note a display as applied.
	var settings := Settings.new()
	settings.monitor = 0
	settings.window_mode = Settings.BORDERLESS
	var before := Settings._display_applied
	settings.apply_display(PackedStringArray(["--screen", "1"]))
	settings.apply_display(PackedStringArray())
	_check(Settings._display_applied == before, "apply_display with injected arguments leaves nothing applied headless")
	_check(settings.monitor == 0 and settings.window_mode == Settings.BORDERLESS,
			"apply_display never rewrites the settings' own values")

	if _failures.is_empty():
		print("settings_cmdline_window_test: ok")
	else:
		print("settings_cmdline_window_test: ", _failures.size(), " failure(s)")
	quit(0 if _failures.is_empty() else 1)
