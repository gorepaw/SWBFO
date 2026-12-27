# Waiting on the main thread for a WorkerThreadPool task (bug report 99).
#   const WorkerTasks = preload("res://rendering/worker_tasks.gd")
#   WorkerTasks.finish(task)
#
# Work that loads resources (a glTF: its textures go through
# ResourceLoader.load) runs on a Thread of its own instead, not a pool task:
#   var id := WorkerTasks.start_loading(func() -> void: holder["scene"] = load_it())
#   if WorkerTasks.is_loaded(id): WorkerTasks.finish_loading(id)  # (main thread)
# In Godot 4.7.2, ResourceLoader.load() inside a pool task hands the load to
# another pool task, and that one drops the last reference to its load token
# without freeing it: one object leaked for every texture loaded so, for
# good (a soldier's body ~6, a townsperson's look ~3, a capital ship's
# model ~3; "ObjectDB instances leaked at exit"). On a Thread of its own the
# load runs right there and leaks nothing (worker_load_leak_test.gd).
extends RefCounted

static var _loading := {}  # start_loading's id -> its Thread (null: it ran on the spot)
static var _next_loading := 1


# Waits for task `task` here on the main thread, doing the drawing's queued
# work meanwhile. A model made on a worker (glTF, Battlefront's objects)
# asks the drawing things that only the main thread answers, as it does each
# frame: waiting outright, neither went on and the game hung (leaving while
# townspeople or capital ships were loading).
static func finish(task: int) -> void:
	while not WorkerThreadPool.is_task_completed(task):
		RenderingServer.force_sync()
		OS.delay_usec(500)
	WorkerThreadPool.wait_for_task_completion(task)


# Runs `work` on a Thread of its own (from the main thread): its id (> 0),
# for is_loaded and finish_loading, which every id must be given once. If no
# thread can be started, `work` runs here and now.
static func start_loading(work: Callable) -> int:
	var id := _next_loading
	_next_loading += 1
	var thread := Thread.new()
	if thread.start(work) != OK:
		work.call()
		thread = null
	_loading[id] = thread
	return id


# Whether start_loading's `id` has done its work (finish_loading it then: it
# won't wait). An id that's been finished is done.
static func is_loaded(id: int) -> bool:
	var thread: Thread = _loading.get(id)
	return thread == null or not thread.is_alive()


# Waits for start_loading's `id` here on the main thread, doing the
# drawing's queued work meanwhile, as finish does (bug report 99), and lets
# its thread go.
static func finish_loading(id: int) -> void:
	if not _loading.has(id):
		return
	var thread: Thread = _loading[id]
	_loading.erase(id)
	if thread == null:
		return
	while thread.is_alive():
		RenderingServer.force_sync()
		OS.delay_usec(500)
	thread.wait_to_finish()


# How many start_loading ids aren't finished yet (tests).
static func loading_count() -> int:
	return _loading.size()
