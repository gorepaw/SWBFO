# How far the world is drawn: the player's View Distance (Settings.view_distance,
# 0.75..2.0) times each thing's own reach. It scales a town's props, creatures
# and smoke (SwgCity), the bushes, grass and trees (SwgFlora), how far the
# terrain keeps its detail (SwgTerrainStreamer) and how far people cast the
# sun's shadow (game_session). Rooms' insides keep theirs: they're seen from
# close by only.
#
#   ViewDistance.scale = 1.5      # Settings.apply()
#   var reach := ViewDistance.of(260.0)
#
# A world takes it when it's placed: a change shows from the next world loaded
# (people's shadows at once).
extends RefCounted

const MIN := 0.75
const MAX := 2.0

static var scale := 1.0


static func of(meters: float) -> float:
	return meters * scale


static func set_scale(value: float) -> void:
	scale = clampf(value, MIN, MAX)
