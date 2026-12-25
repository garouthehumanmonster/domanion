class_name SfxManager
extends Node3D

var muted: bool = false
var _streams: Dictionary = {}
var _ui_player: AudioStreamPlayer
var _pool: Array[AudioStreamPlayer3D] = []
var _next_idx: int = 0
var _last_play_ms: Dictionary = {}

func _ready() -> void:
	_ui_player = AudioStreamPlayer.new()
	_ui_player.volume_db = -8.0
	add_child(_ui_player)
	for i in range(10):
		var p := AudioStreamPlayer3D.new()
		p.max_distance = 170.0
		p.unit_size = 18.0
		p.volume_db = -7.0
		add_child(p)
		_pool.append(p)
	_streams["click"] = _synth_tone(660.0, 520.0, 0.055, 0.25, false)
	_streams["train"] = _synth_tone(440.0, 660.0, 0.14, 0.30, false)
	_streams["build"] = _synth_tone(210.0, 140.0, 0.18, 0.36, true)
	_streams["order"] = _synth_tone(580.0, 740.0, 0.09, 0.24, false)
	_streams["clang"] = _synth_tone(1280.0, 620.0, 0.11, 0.32, true)
	_streams["bow"] = _synth_tone(320.0, 180.0, 0.08, 0.26, true)
	_streams["thud"] = _synth_tone(120.0, 48.0, 0.28, 0.45, true)
	_streams["horn"] = _synth_tone(196.0, 220.0, 0.48, 0.38, false)

func _synth_tone(f0: float, f1: float, dur: float, amp: float, noisy: bool) -> AudioStreamWAV:
	var sr := 22050
	var count := maxi(int(sr * dur), 128)
	var data := PackedByteArray()
	data.resize(count * 2)
	var phase := 0.0
	var rng := RandomNumberGenerator.new()
	rng.seed = int(f0 * 17.0 + f1)
	for i in range(count):
		var t := float(i) / float(count)
		var env := (1.0 - t) * (1.0 - t)
		var freq := lerpf(f0, f1, t)
		phase += TAU * freq / float(sr)
		var s := sin(phase)
		if noisy:
			s = s * 0.55 + rng.randf_range(-1.0, 1.0) * 0.45
		var v := clampi(int(s * env * amp * 32767.0), -32767, 32767)
		data[i * 2] = v & 0xFF
		data[i * 2 + 1] = (v >> 8) & 0xFF
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = sr
	wav.stereo = false
	wav.data = data
	return wav

func play_ui(name_key: String) -> void:
	if muted or not _streams.has(name_key):
		return
	_ui_player.stream = _streams[name_key]
	_ui_player.pitch_scale = randf_range(0.95, 1.05)
	_ui_player.play()

func play_alert() -> void:
	if muted or not _streams.has("horn"):
		return
	_ui_player.stream = _streams["horn"]
	_ui_player.pitch_scale = 0.96
	_ui_player.play()

func play_world(name_key: String, world_pos: Vector3, cooldown_ms: int = 90) -> void:
	if muted or not _streams.has(name_key) or _pool.is_empty():
		return
	var now := Time.get_ticks_msec()
	if now - int(_last_play_ms.get(name_key, 0)) < cooldown_ms:
		return
	_last_play_ms[name_key] = now
	var p := _pool[_next_idx]
	_next_idx = (_next_idx + 1) % _pool.size()
	p.position = world_pos
	p.stream = _streams[name_key]
	p.pitch_scale = randf_range(0.90, 1.12)
	p.play()
