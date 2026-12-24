# Model templates kept in static caches to be duplicated (soldier.gd's
# weapons and props, bf2_map.gd's chunks, decor_view.gd's pieces,
# cantina_lights.gd's disco ball) are nodes never in the tree, so nothing
# frees them. Left at exit, their meshes' render instances outlive the
# meshes: the RenderingServer frees its mesh storage before the instances
# still left, and freeing such an instance then touches the freed mesh. In the
# release build that crashed every quit (0xc0000005 at SWBFO.exe+0x17169, or
# heap corruption 0xc0000374, in ~RendererSceneCull at the end of
# Main::cleanup); the editor only listed the leaked nodes.
#
# keep() takes one in; a node on the root frees them all when the scene tree
# is deleted (quitting, any way), before the engine shuts its servers down.
extends Node

const SELF_PATH := "res://rendering/model_templates.gd"

static var _kept: Array = []      # the templates (Node), freed with the keeper
static var _keeper: Node = null   # the one on the root


# `template` (null: nothing) kept to be freed at exit; returns it.
static func keep(template: Node) -> Node:
	if template == null:
		return null
	_kept.append(template)
	if _keeper == null or not is_instance_valid(_keeper):
		var tree := Engine.get_main_loop() as SceneTree
		if tree != null and tree.root != null:
			_keeper = (load(SELF_PATH) as GDScript).new()
			_keeper.name = "ModelTemplates"
			tree.root.add_child.call_deferred(_keeper)
	return template


func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		free_all()


# Frees every kept template (any copies made of them are their own nodes).
static func free_all() -> void:
	for template: Variant in _kept:
		if is_instance_valid(template) and not (template as Node).is_inside_tree():
			(template as Node).free()
	_kept.clear()
	_keeper = null
