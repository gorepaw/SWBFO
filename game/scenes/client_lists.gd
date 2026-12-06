# The client's lists (its remotes, a planet's vendors, quest people, mission
# terminals...), each built once a frame however many ask: every call to one
# of the client's getters builds its whole list anew (a planet's hundreds of
# places, each a Dictionary; all of its people for get_remotes), and a frame
# asked for them a dozen times over.
#
#   ClientLists.next_step()                       # the session, after each client.update()
#   for v in ClientLists.of(client, &"get_vendors"): ...
#
# What comes back is shared with the frame's other readers: read it, don't
# change it (a caller that adds to its list asks the client itself).
extends RefCounted

static var _lists := {}       # the getter's name -> what it returned this step
static var _client_id := 0    # whose they are
static var _frame := -1       # the engine's frame they were built in


# A new step: the client has moved on, and its lists with it.
static func next_step() -> void:
	_lists.clear()


static func of(client: Object, getter: StringName) -> Array:
	# (Another client's, or a frame no session stepped: built again.)
	var frame := Engine.get_process_frames()
	if client.get_instance_id() != _client_id or frame != _frame:
		_client_id = client.get_instance_id()
		_frame = frame
		_lists.clear()
	var list: Variant = _lists.get(getter)
	if list == null:
		list = client.call(getter)
		_lists[getter] = list
	return list
