# Waiting on the main thread for a WorkerThreadPool task (bug report 99).
#   const WorkerTasks = preload("res://rendering/worker_tasks.gd")
#   WorkerTasks.finish(task)
extends RefCounted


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
