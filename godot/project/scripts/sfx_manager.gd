class_name SfxManager
extends Node3D

var muted: bool = false:
	set(v):
		muted = v
		if _amb_player != null:
			if muted:
				_amb_player.stop()
			elif not _amb_player.playing and _amb_player.stream != null:
				_amb_player.play()
		if _peace_player != null:
			if muted:
				_peace_player.stop()
				_war_player.stop()
			elif not _peace_player.playing and _peace_player.stream != null:
				_peace_player.play()
				_war_player.play()

var music_gain: float = 0.70:
	set(v):
		music_gain = clampf(v, 0.0, 1.0)
		_apply_music_gains()
var sfx_gain: float = 1.0:
	set(v):
		sfx_gain = clampf(v, 0.0, 1.0)
		_apply_sfx_gains()

var _streams: Dictionary = {}
var _ui_player: AudioStreamPlayer
var _horn_player: AudioStreamPlayer
var _amb_player: AudioStreamPlayer
var _peace_player: AudioStreamPlayer
var _war_player: AudioStreamPlayer
var _war_blend: float = 0.0
var _pool: Array[AudioStreamPlayer3D] = []
var _next_idx: int = 0
var _last_play_ms: Dictionary = {}

func _ready() -> void:
	_ui_player = AudioStreamPlayer.new()
	_ui_player.volume_db = -10.5
	add_child(_ui_player)

	_horn_player = AudioStreamPlayer.new()
	_horn_player.volume_db = -12.5
	add_child(_horn_player)

	_amb_player = AudioStreamPlayer.new()
	_amb_player.volume_db = -20.0
	var amb := load("res://assets/audio/meadow_ambience.wav") as AudioStreamWAV
	if amb != null:
		amb.loop_mode = AudioStreamWAV.LOOP_FORWARD
		amb.loop_end = int(amb.get_length() * amb.mix_rate)
		_amb_player.stream = amb
	add_child(_amb_player)
	if not muted and _amb_player.stream != null:
		_amb_player.play()

	_peace_player = AudioStreamPlayer.new()
	_peace_player.volume_db = -14.0
	var pm := load("res://assets/audio/peace_theme.wav") as AudioStreamWAV
	if pm != null:
		pm.loop_mode = AudioStreamWAV.LOOP_FORWARD
		pm.loop_end = int(pm.get_length() * pm.mix_rate)
		_peace_player.stream = pm
	add_child(_peace_player)

	_war_player = AudioStreamPlayer.new()
	_war_player.volume_db = -80.0
	var wm := load("res://assets/audio/war_theme.wav") as AudioStreamWAV
	if wm != null:
		wm.loop_mode = AudioStreamWAV.LOOP_FORWARD
		wm.loop_end = int(wm.get_length() * wm.mix_rate)
		_war_player.stream = wm
	add_child(_war_player)
	if not muted:
		if _peace_player.stream != null: _peace_player.play()
		if _war_player.stream != null: _war_player.play()

	for i in range(10):
		var p := AudioStreamPlayer3D.new()
		p.max_distance = 170.0
		p.unit_size = 28.0
		p.volume_db = -1.5
		add_child(p)
		_pool.append(p)

	var file_map := {
		"click": "res://assets/audio/ui_click.wav",
		"train": "res://assets/audio/train_chime.wav",
		"build": "res://assets/audio/build_hammer.wav",
		"order": "res://assets/audio/order_ping.wav",
		"clang": "res://assets/audio/sword_clash.wav",
		"bow": "res://assets/audio/bow_twang.wav",
		"thud": "res://assets/audio/catapult_thud.wav",
		"horn": "res://assets/audio/war_horn.wav",
		"fanfare": "res://assets/audio/age_fanfare.wav",
	}
	for k in file_map.keys():
		var st := load(String(file_map[k])) as AudioStream
		if st != null:
			_streams[k] = st

func play_ui(name_key: String) -> void:
	if muted or not _streams.has(name_key):
		return
	_ui_player.stream = _streams[name_key]
	_ui_player.pitch_scale = randf_range(0.96, 1.04)
	_ui_player.play()

func play_alert() -> void:
	if muted or not _streams.has("horn"):
		return
	_horn_player.stream = _streams["horn"]
	_horn_player.pitch_scale = 0.96
	_horn_player.play()

func play_fanfare() -> void:
	if muted or not _streams.has("fanfare"):
		return
	_ui_player.stream = _streams["fanfare"]
	_ui_player.pitch_scale = 1.0
	_ui_player.play()

var listener_focus := Vector3(2048.0, 0.0, 2048.0)
var listener_radius: float = 95.0

func play_world(name_key: String, world_pos: Vector3, cooldown_ms: int = 90) -> void:
	if muted or not _streams.has(name_key) or _pool.is_empty():
		return
	# Scale camera-distance gating with zoom so zoomed-out visible clashes stay audible!
	if world_pos.distance_to(listener_focus) > listener_radius:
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

func _apply_sfx_gains() -> void:
	var db_off := linear_to_db(maxf(sfx_gain, 0.001)) if sfx_gain > 0.001 else -80.0
	if _ui_player != null: _ui_player.volume_db = -10.5 + db_off
	if _horn_player != null: _horn_player.volume_db = -12.5 + db_off
	for p in _pool:
		p.volume_db = -1.5 + db_off

func _apply_music_gains() -> void:
	if _peace_player == null or _war_player == null:
		return
	if muted or music_gain <= 0.001:
		_peace_player.volume_db = -80.0
		_war_player.volume_db = -80.0
		return
	var m_db := linear_to_db(music_gain)
	var pw := maxf(1.0 - _war_blend, 0.001)
	var ww := maxf(_war_blend, 0.001)
	_peace_player.volume_db = -14.5 + m_db + linear_to_db(pw) if pw > 0.02 else -80.0
	_war_player.volume_db = -13.0 + m_db + linear_to_db(ww) if ww > 0.02 else -80.0

func update_music_state(delta: float, combat_active: bool) -> void:
	if _peace_player == null or _war_player == null:
		return
	var target := 1.0 if combat_active else 0.0
	_war_blend = lerpf(_war_blend, target, clampf(delta * 0.65, 0.0, 1.0))
	_apply_music_gains()
