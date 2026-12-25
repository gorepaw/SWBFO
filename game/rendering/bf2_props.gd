# Battlefront II models drawn in the open world outside a battlefield: a
# player city's command post (docs/CITY_BATTLES.md Part 7) is the control
# zone a city battle's posts are, from any exported map's models (they're
# all the one model). Loaded once, copied for each that stands.
extends RefCounted

const MODEL_DIRS := ["res://imported_assets/maps/cor1/models", "res://imported_assets/maps/dag1/models",
		"res://imported_assets/maps/dea1/models"]

# Every prop standing (structures_view.gd puts them in it): a city battle's
# posts draw no second model where one is (city_battle_posts.gd).
const GROUP := "bf2_structure_props"

static var _templates := {}  # model name -> Node3D (or null: not found)


# A copy of the model `name` (e.g. "com_bldg_controlzone"), or null if no
# exported map has it.
static func model(name: String) -> Node3D:
	if not _templates.has(name):
		_templates[name] = null
		for dir: String in MODEL_DIRS:
			var path := dir.path_join(name + ".gltf")
			if not FileAccess.file_exists(path):
				continue
			var document := GLTFDocument.new()
			var state := GLTFState.new()
			if document.append_from_file(ProjectSettings.globalize_path(path), state) == OK:
				_templates[name] = document.generate_scene(state) as Node3D
				break
	var template: Node3D = _templates[name]
	return template.duplicate() as Node3D if template != null else null
