# An emitter of a Galaxies particle effect whose particles carry effects
# of their own (swgtool's "attach": a survey's sample is invisible
# carriers, each a geyser of dust and rocks): carriers start at its rate,
# each somewhere on a disc `shape` across around it, and play what they
# carry where they are for their life, then stop it and let it fade.
# Carriers stand still (a moving one's path isn't drawn). Made by
# swg_particles.gd, beside its CPUParticles3D, and answers as they do:
# emitting (false: every carrier stops now), preprocess (seconds already
# run when it's made: begun with carriers of every age), lifetime (how long
# what they carry lingers once stopped) and restart().
extends Node3D

const MAX_CARRIERS := 10  # at once (a survey's ~20, a few geysers each)

@export var rate := 1.0                     # carriers a second
@export var life := Vector2(1, 1)           # a carrier's, s: low, high
@export var shape := 0.0                    # m across the disc they start on
@export var attach := PackedStringArray()   # what each carries: effect JSONs
@export var emitting := true:
	set(value):
		emitting = value
		if not value:
			for c: Dictionary in _carriers:
				c["left"] = minf(float(c["left"]), 0.0)
@export var preprocess := 0.0
@export var lifetime := 1.0

var _templates := {}  # effect JSON -> it loaded (null: unreadable), copied for each carrier
var _carriers: Array[Dictionary] = []  # {"node", "left" (s of its life), "gone" (s till freed)}
var _due := 0.0


func _ready() -> void:
	if preprocess > 0.0 and emitting:
		# Already running: as many carriers as live at once, of every age.
		var count := mini(roundi(rate * (life.x + life.y) / 2.0), MAX_CARRIERS)
		for i in count:
			var span := randf_range(life.x, life.y)
			_start(span, randf() * span)


func restart() -> void:
	for c: Dictionary in _carriers:
		if is_instance_valid(c["node"]):
			(c["node"] as Node).queue_free()
	_carriers.clear()
	_due = 0.0
	emitting = true


func _process(delta: float) -> void:
	if emitting:
		_due += rate * delta
		while _due >= 1.0:
			_due -= 1.0
			if _carriers.size() < MAX_CARRIERS:
				_start(randf_range(life.x, life.y), 0.0)
	for i in range(_carriers.size() - 1, -1, -1):
		var c := _carriers[i]
		var node: Node3D = c["node"]
		c["left"] = float(c["left"]) - delta
		if float(c["left"]) <= 0.0 and not c.has("stopped"):
			c["stopped"] = true
			for child: Node in node.get_children():
				child.set("emitting", false)
		if float(c["left"]) <= -float(c["gone"]):
			node.queue_free()
			_carriers.remove_at(i)


# A carrier `span` s long, `age` s into it.
func _start(span: float, age: float) -> void:
	var node := Node3D.new()
	var linger := 0.0
	for path: String in attach:
		var effect := _template(path)
		if effect == null:
			continue
		# Its emitters (a carried effect's own carriers too).
		for child: Node in effect.get_children():
			if not (child is CPUParticles3D or child.get_script() == get_script()):
				continue
			var emitter := child.duplicate()
			var lasts := float(emitter.get("lifetime"))
			emitter.set("preprocess", minf(age, lasts))
			linger = maxf(linger, lasts)
			node.add_child(emitter)
	if node.get_child_count() == 0:
		node.free()
		return
	var at := Vector2.from_angle(randf() * TAU) * sqrt(randf()) * shape / 2.0
	node.position = Vector3(at.x, 0, at.y)
	add_child(node)
	_carriers.append({"node": node, "left": span - age, "gone": linger + 0.2})


func _template(path: String) -> Node3D:
	if not _templates.has(path):
		# (Loaded here, not preloaded: swg_particles.gd preloads this.)
		_templates[path] = load("res://rendering/swg_particles.gd").load_effect(path)
	return _templates[path]


func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		for effect: Variant in _templates.values():
			if effect != null:
				(effect as Node).free()
