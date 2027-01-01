# An arcade cabinet's sounds: square waves, as its one-bit picture deserves.
# Each cue is a run of [Hz, seconds] notes (0 Hz: silence), made once.
extends Node

const RATE := 22050
const LEVEL := 34        # of 127: a square wave is loud for its height
const VOICES := 4
const CUES := {
	&"wall": [[220, 0.018]],
	&"paddle": [[330, 0.03]],
	&"brick": [[523, 0.03]],
	&"crack": [[262, 0.02], [196, 0.025]],
	&"launch": [[262, 0.03], [392, 0.04]],
	&"power": [[392, 0.045], [523, 0.045], [659, 0.045], [784, 0.07]],
	&"life": [[659, 0.07], [784, 0.07], [1047, 0.07], [1319, 0.14]],
	&"lost": [[330, 0.09], [247, 0.09], [185, 0.09], [123, 0.2]],
	&"clear": [[523, 0.08], [659, 0.08], [784, 0.08], [0, 0.03], [784, 0.06], [1047, 0.2]],
	&"over": [[392, 0.16], [330, 0.16], [262, 0.16], [196, 0.36]],
	&"start": [[262, 0.06], [330, 0.06], [392, 0.06], [523, 0.12]],
}

var _streams := {}
var _voices: Array[AudioStreamPlayer] = []
var _next := 0


func _ready() -> void:
	for i in VOICES:
		var p := AudioStreamPlayer.new()
		p.volume_db = -10.0
		if AudioServer.get_bus_index("SFX") >= 0:
			p.bus = &"SFX"
		add_child(p)
		_voices.append(p)


# `pitch`: 2.0 is an octave up (a run of bricks climbs).
func play(cue: StringName, pitch := 1.0) -> void:
	if _voices.is_empty() or not CUES.has(cue):
		return
	if not _streams.has(cue):
		_streams[cue] = make(CUES[cue])
	var p := _voices[_next]
	_next = (_next + 1) % _voices.size()
	p.stream = _streams[cue]
	p.pitch_scale = pitch
	p.play()


func stop() -> void:
	for p in _voices:
		p.stop()


static func make(notes: Array) -> AudioStreamWAV:
	var data := PackedByteArray()
	for note: Array in notes:
		var hz := float(note[0])
		var count := int(float(note[1]) * RATE)
		for i in count:
			var value := 0
			if hz > 0.0:
				# (Its last few milliseconds fade, or each note would click.)
				var fade := minf(1.0, float(count - i) / (RATE * 0.004))
				value = roundi((LEVEL if fmod(i * hz / RATE, 1.0) < 0.5 else -LEVEL) * fade)
			data.append(value & 0xFF)
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_8_BITS
	wav.mix_rate = RATE
	wav.data = data
	return wav
