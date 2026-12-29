# The frame-rate counter (Settings.show_fps, the Graphics page's Show FPS):
# frames a second and the frame's time, in the window's top-right corner
# over every screen. Hidden with the HUD (F10: its canvas is culled).
#
#   FpsCounter.show_on(get_tree().root, true)   # Settings.apply_graphics()
extends CanvasLayer

const NODE_NAME := &"FpsCounter"
const REFRESH := 0.25  # seconds between readings

static var _shown: Node  # the one on the root, if any (added deferred: not yet its child)

var _label: Label
var _wait := 0.0


func _init() -> void:
	name = NODE_NAME
	layer = 120
	process_mode = Node.PROCESS_MODE_ALWAYS
	_label = Label.new()
	_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	_label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_label.label_settings = LabelSettings.new()
	_label.label_settings.font_color = Color(0.85, 0.95, 1.0)
	_label.label_settings.outline_color = Color(0, 0, 0, 0.85)
	add_child(_label)


func _process(delta: float) -> void:
	_wait -= delta
	if _wait > 0.0:
		return
	_wait = REFRESH
	var fps := Engine.get_frames_per_second()
	_label.text = "%d FPS  %.1f ms" % [roundi(fps), 1000.0 / maxf(fps, 1.0)]
	var tall := get_viewport().get_visible_rect().size.y
	_label.label_settings.font_size = maxi(11, roundi(tall / 48.0))
	_label.label_settings.outline_size = maxi(2, roundi(tall / 360.0))
	_label.reset_size()
	_label.position = Vector2(get_viewport().get_visible_rect().size.x - _label.size.x - tall * 0.012, tall * 0.008)


# Where the readout is (pixels); empty: not shown.
static func rect() -> Rect2:
	if not is_instance_valid(_shown) or _shown.is_queued_for_deletion() or not _shown.is_inside_tree():
		return Rect2()
	return (_shown as Node).get("_label").get_global_rect()


# The counter on `root` (added once, kept across scenes) or taken off.
static func show_on(root: Window, on: bool) -> void:
	var there := is_instance_valid(_shown) and not _shown.is_queued_for_deletion()
	if on and not there:
		_shown = new()
		# (Deferred: the first Settings applied is in a scene's _ready, the root busy.)
		root.add_child.call_deferred(_shown)
	elif not on and there:
		_shown.name = &"FpsCounterGone"  # (one shown again this frame takes the name)
		_shown.queue_free()
		_shown = null
